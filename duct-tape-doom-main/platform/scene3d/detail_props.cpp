/* [personal] Detail props: small static voxel objects generated from the map,
   purely visual (no collision, no gameplay effect), drawn through the same
   voxel instance path as Cheello's Voxel Doom models (VoxelInstance,
   world.vert's local mesh, MODE_VOXEL lighting), so they take the same sector
   light, bake, lamp tint and contact darkening as the voxel monsters beside
   them. They do not need -voxeldoom: the models are built here in code.

   Models (1 voxel = 1 map unit, colours snapped to PLAYPAL, several variants):
   pebbles, rubble chunks, broken concrete with rebar, bones, bone piles,
   skulls, candle groups (glowing flames), bolts and nuts, crushed cans,
   dented canisters, cable coils, flesh chunks, stalagmite stumps.

   Placement, deterministic (seeded by FNV-1a over the map's lumps, hashes
   only, from the THINGS lump rather than live mobjs):
   - along wall feet and in concave corners, by the wall's texture class
     (data/texture-classes.json -> detail_props_classes.inc): rubble more in
     corrupted and hell areas and on stone/rock/hell walls; tech bits by
     computer and tech panel walls in tech areas; flesh by flesh walls and
     floors; bones in hell areas and by skull walls; stalagmite stumps by
     cave rock; candles in front of sacred reliefs (altars) in hell;
   - around map things: bones or gibs near corpses and gore, candles near
     candles, candelabra and skull piles (and torches in hell), tech bits by
     tech columns and lamps, stumps by stalagmites; candle groups along the
     edges of pentagram floors.
   Never in liquids, damaging, sky-floored, teleporter, door, lift or other
   moving sectors; at least 64 units from lines with specials (switches,
   doors, lifts, teleporters), 64 from items, player starts and teleport
   destinations, 128 from keys; clear of decorations and every wall.

   [personal] Research clutter (detail_props_research.inc; researchClutter,
   researchClutterAmount, own cap): lab glassware, binders, keyboards, broken
   monitors, data cartridges, toppled stools, crate planks, wire bundles and
   crumpled paper at wall feet of research rooms (researchSectors()), spent
   casings by dead and living soldiers.

   Settings: detailProps (on/off), detailPropsAmount (density, 1 = subtle);
   autoDetailDebug paints them in loud colours (a colour per kind). */
#include "internal.h"
#include "../voxel_model.h"
#include <memory>

namespace doom3d {
namespace {
enum PropCat { CAT_OTHER,CAT_TECH,CAT_METAL,CAT_STONE,CAT_ROCK,CAT_HELL,CAT_FLESH,CAT_WOOD,CAT_NOPROP,CAT_TELEPORT,CAT_LIQUID };
enum { PF_BONES=1,PF_SACRED=2,PF_PENTAGRAM=4,PF_CORRUPT=8,PF_CAVE=16,PF_RUBBLE=32,PF_DAMAGING=64,PF_HELLTAG=128,PF_FLESHTAG=256 };
struct PropClass { const char *name; int cat; int flags; };
#include "detail_props_classes.inc"

enum Kind { K_PEBBLES,K_CHUNKS,K_CONCRETE,K_BONE,K_BONEPILE,K_SKULL,K_CANDLES,K_BOLTS,K_CAN,K_CANISTER,K_COIL,K_FLESH,K_STALAGMITE,
            // [personal] Research clutter (detail_props_research.inc).
            K_GLASSWARE,K_BINDER,K_KEYBOARD,K_MONITOR,K_CARTRIDGE,K_STOOL,K_CRATEBITS,K_CASINGS,K_WIRES,K_PAPERBALL,
            // [personal] Stone debris (detail_props_stone.inc).
            K_COBBLE,K_STONEPILE,K_GRAVEL,K_BOULDER,K_FRESH,K_COUNT };
constexpr int K_RESEARCH=K_GLASSWARE,K_STONE=K_COBBLE;
const char *kindNames[K_COUNT]={"pebbles","chunks","concrete","bone","bonepile","skull","candles","bolts","can","canister","coil","flesh","stalagmite",
                                "glassware","binder","keyboard","monitor","cartridges","stool","cratebits","casings","wires","paperball",
                                "cobble","stonepile","gravel","boulder","fragments"};
constexpr int variants=6;
constexpr int keyBase=-60000000; // image and voxel mesh keys: keyBase-index (see images in scene3d.h)

// ---- Texture classes ------------------------------------------------------
PropClass classify(const char *name,bool flat) {
    const PropClass *table=flat?propFlats:propTextures;
    size_t count=flat?sizeof(propFlats)/sizeof(propFlats[0]):sizeof(propTextures)/sizeof(propTextures[0]);
    const PropClass *end=table+count;
    const PropClass *found=std::lower_bound(table,end,name,[](const PropClass &c,const char *n){return strcmp(c.name,n)<0;});
    if(found!=end&&!strcmp(found->name,name))return *found;
    // Not an Ultimate Doom name (Doom II, PWADs): a few prefix rules.
    auto starts=[&](const char *p){return strncmp(name,p,strlen(p))==0;};
    if(flat) {
        for(const char *p:{"NUKAGE","FWATER","LAVA","BLOOD","SLIME"})if(starts(p))return {"",CAT_LIQUID,PF_DAMAGING};
        if(starts("GATE"))return {"",CAT_TELEPORT,PF_PENTAGRAM};
        for(const char *p:{"RROCK","GRNROCK","MFLR8"})if(starts(p))return {"",CAT_ROCK,PF_CAVE};
        if(starts("SFLR")||starts("FLAT5_6"))return {"",CAT_FLESH,PF_FLESHTAG};
        return {"",CAT_OTHER,0};
    }
    for(const char *p:{"SW1","SW2","DOOR","BIGDOOR","EXIT","PLAT","STEP","LITE","SKY"})if(starts(p))return {"",CAT_NOPROP,0};
    for(const char *p:{"TEK","COMP","SPACE","SILVER","STARTAN","STARG","SHAWN"})if(starts(p))return {"",CAT_TECH,0};
    for(const char *p:{"ROCK","ASH","SP_ROCK","BSTONE","TANROCK","MODWALL"})if(starts(p))return {"",CAT_ROCK,PF_CAVE};
    for(const char *p:{"STONE","CEMENT","BRICK","MARB","PANEL"})if(starts(p))return {"",CAT_STONE,0};
    for(const char *p:{"SK","FLESH","SP_DUDE","BLOD","ZDOOR"})if(starts(p))return {"",CAT_FLESH,PF_FLESHTAG};
    for(const char *p:{"FIRE","GST","REDWALL"})if(starts(p))return {"",CAT_HELL,PF_HELLTAG};
    for(const char *p:{"METAL","SUPPORT","PIPE","BROWN","CRATE","SLAD"})if(starts(p))return {"",CAT_METAL,0};
    return {"",CAT_OTHER,0};
}
PropClass textureClass(int texture) {
    if(texture<=0)return {"",CAT_OTHER,0};
    char name[9]={};R_TextureName(texture,name);
    return classify(name,false);
}
PropClass flatClass(int pic) {
    if(pic<0||pic>=numflats)return {"",CAT_OTHER,0};
    char name[9]={};memcpy(name,lumpinfo[firstflat+pic].name,8);
    for(char &c:name)c=(char)toupper((unsigned char)c);
    return classify(name,true);
}

// ---- Palette ----------------------------------------------------------------
struct Rgb { float r,g,b; };
Rgb operator*(Rgb a,float f) {return {a.r*f,a.g*f,a.b*f};}
Rgb mixRgb(Rgb a,Rgb b,float t) {return {a.r+(b.r-a.r)*t,a.g+(b.g-a.g)*t,a.b+(b.b-a.b)*t};}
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

// ---- Procedural voxel models ---------------------------------------------------
struct Rng {
    uint32_t s;
    uint32_t next() {s=hash32(s+0x9e3779b9u);return s;}
    int range(int a,int b) {return b<=a?a:a+(int)(next()%(uint32_t)(b-a+1));}
    float unit() {return (next()&0xffffff)/16777216.0f;}
    bool chance(float p) {return unit()<p;}
};
// z up; cells hold a palette index, 0x100 marks a glowing (flame) voxel, -1 empty.
struct Grid {
    int w,d,h;std::vector<int16_t> c;
    Grid(int w_,int d_,int h_):w(w_),d(d_),h(h_),c((size_t)w_*d_*h_,-1) {}
    bool in(int x,int y,int z) const {return x>=0&&y>=0&&z>=0&&x<w&&y<d&&z<h;}
    int get(int x,int y,int z) const {return in(x,y,z)?c[((size_t)x*d+y)*h+z]:-1;}
    void set(int x,int y,int z,Rgb col,bool glow=false) {if(in(x,y,z))c[((size_t)x*d+y)*h+z]=(int16_t)(paletteIndex(col)|(glow?0x100:0));}
    void clear(int x,int y,int z) {if(in(x,y,z))c[((size_t)x*d+y)*h+z]=-1;}
    // The lowest free z over a footprint (things settle on what is below).
    int top(int x0,int y0,int x1,int y1) const {
        int z=0;
        for(int x=x0;x<=x1;++x)for(int y=y0;y<=y1;++y)for(int k=h-1;k>=0;--k)if(get(x,y,k)>=0){z=std::max(z,k+1);break;}
        return z;
    }
};
Rgb jitter(Rng &rng,Rgb c,float amount) {float f=1+(rng.unit()*2-1)*amount;return c*f;}
const Rgb bone={0.74f,0.67f,0.52f},boneDark={0.50f,0.43f,0.32f},wax={0.84f,0.78f,0.60f},
    rust={0.42f,0.24f,0.13f},steel={0.42f,0.42f,0.44f},fleshRed={0.42f,0.07f,0.05f},fleshPink={0.58f,0.22f,0.17f};

void stones(Grid &g,Rng &rng,Rgb base,int count,int maxSize) {
    for(int i=0;i<count;++i) {
        int sx=rng.range(1,i==0?maxSize:std::max(1,maxSize-1)),sy=rng.range(1,i==0?maxSize:std::max(1,maxSize-1));
        int sh=sx*sy>=4?rng.range(1,2):1;
        int x=rng.range(0,g.w-sx),y=rng.range(0,g.d-sy),z=g.top(x,y,x+sx-1,y+sy-1);
        if(z+sh>g.h)sh=g.h-z;
        Rgb c=jitter(rng,base,0.22f);
        for(int a=0;a<sx;++a)for(int b=0;b<sy;++b)for(int k=0;k<sh;++k) {
            bool corner=(a==0||a==sx-1)&&(b==0||b==sy-1)&&sx>1&&sy>1;
            if(corner&&k==sh-1&&rng.chance(0.45f))continue;
            g.set(x+a,y+b,z+k,jitter(rng,c*(k==sh-1?1.08f:0.9f),0.07f));
        }
    }
}
Grid pebbles(Rng &rng,Rgb base) {
    Grid g(11,11,3);stones(g,rng,base,rng.range(5,9),3);return g;
}
Grid chunks(Rng &rng,Rgb base) {
    Grid g(13,11,7);
    int n=rng.range(2,4);
    for(int i=0;i<n;++i) {
        int sx=rng.range(3,i==0?6:5),sy=rng.range(3,5),sh=rng.range(2,i==0?4:3);
        int x=rng.range(0,g.w-sx),y=rng.range(0,g.d-sy),z=g.top(x,y,x+sx-1,y+sy-1);
        if(z+sh>g.h)sh=g.h-z;
        Rgb c=jitter(rng,base,0.18f);
        for(int a=0;a<sx;++a)for(int b=0;b<sy;++b)for(int k=0;k<sh;++k) {
            int edges=(a==0||a==sx-1)+(b==0||b==sy-1)+(k==sh-1);
            if(edges>=2&&rng.chance(edges==3?0.7f:0.3f))continue;
            Rgb v=c*(k==sh-1?1.06f:0.88f);
            if(rng.chance(0.08f))v=v*0.7f;
            g.set(x+a,y+b,z+k,jitter(rng,v,0.06f));
        }
    }
    stones(g,rng,base*0.9f,rng.range(2,4),1);
    return g;
}
Grid concrete(Rng &rng,Rgb base) {
    int length=rng.range(9,13),width=rng.range(5,7),thick=2,raise=rng.range(0,3);
    Grid g(length+6,width+2,thick+raise+4);
    Rgb c=mixRgb({0.52f,0.51f,0.48f},base,0.3f);
    std::vector<int> cut(width);for(int &v:cut)v=rng.range(0,3);
    auto slabZ=[&](int x){return x*raise/length;};
    for(int x=0;x<length;++x)for(int y=0;y<width;++y) {
        if(x>=length-cut[y])continue;
        if((x==0)&&(y==0||y==width-1)&&rng.chance(0.6f))continue;
        for(int k=0;k<thick;++k) {
            Rgb v=c*(k==thick-1?1.05f:0.85f);
            if(rng.chance(0.07f))v=v*0.68f;
            g.set(x,y+1,slabZ(x)+k,jitter(rng,v,0.05f));
        }
    }
    // Rebar out of the broken end, bent up or down.
    int rods=rng.range(1,2);
    for(int r=0;r<rods;++r) {
        int y=1+rng.range(1,width-2),start=length-cut[y-1]-1,out=rng.range(2,5),bend=rng.range(0,3);
        int z=slabZ(std::max(0,start))+thick/2;
        for(int x=start;x<std::min(g.w,length+out);++x)g.set(x,y,z,rust*(((x&1)?0.85f:1.0f)));
        int bx=std::min(g.w-1,length+out-1);
        for(int k=1;k<=bend;++k)g.set(bx,y,z+k,rust*0.9f);
    }
    stones(g,rng,c*0.92f,rng.range(1,3),1);
    return g;
}
void boneLine(Grid &g,Rng &rng,int x,int y,int z,int dx,int dy,int length) {
    for(int i=0;i<length;++i)g.set(x+dx*i,y+dy*i,z,jitter(rng,bone*(i==0||i==length-1?0.86f:1.0f),0.06f));
    // Knobby ends across the bone.
    for(int end:{0,length-1}) {
        int ex=x+dx*end,ey=y+dy*end;
        if(rng.chance(0.75f))g.set(ex-dy,ey+dx,z,jitter(rng,boneDark*1.2f,0.05f));
        if(rng.chance(0.5f))g.set(ex+dy,ey-dx,z,jitter(rng,boneDark*1.2f,0.05f));
    }
}
Grid boneSingle(Rng &rng) {
    Grid g(12,5,2);
    int length=rng.range(7,10);
    boneLine(g,rng,1,2,0,1,0,length);
    if(rng.chance(0.4f))g.set(1+rng.range(1,length-2),2,1,bone*0.95f);
    return g;
}
void smallSkull(Grid &g,Rng &rng,int x,int y,int z) {
    for(int a=0;a<3;++a)for(int b=0;b<3;++b)for(int k=0;k<3;++k) {
        if((a!=1&&b!=1&&k==2))continue;
        g.set(x+a,y+b,z+k,jitter(rng,bone*(k==2?1.05f:0.9f),0.05f));
    }
    g.set(x,y,z+1,{0.10f,0.07f,0.05f});g.set(x+2,y,z+1,{0.10f,0.07f,0.05f});
}
Grid bonePile(Rng &rng) {
    Grid g(14,14,5);
    int n=rng.range(3,5);
    static const int dirs[8][2]={{1,0},{0,1},{1,1},{1,-1},{-1,0},{0,-1},{-1,-1},{-1,1}};
    for(int i=0;i<n;++i) {
        const int *d=dirs[rng.range(0,7)];int length=rng.range(5,9);
        int x=d[0]>0?rng.range(1,g.w-length-1):d[0]<0?rng.range(length,g.w-2):rng.range(2,g.w-3);
        int y=d[1]>0?rng.range(1,g.d-length-1):d[1]<0?rng.range(length,g.d-2):rng.range(2,g.d-3);
        int z=0;for(int k=0;k<length;++k)z=std::max(z,g.top(x+d[0]*k,y+d[1]*k,x+d[0]*k,y+d[1]*k));
        if(z>=g.h)continue;
        boneLine(g,rng,x,y,std::min(z,2),d[0],d[1],length);
    }
    // Ribs: short arcs standing up.
    if(rng.chance(0.5f)) {
        int x=rng.range(2,g.w-6),y=rng.range(2,g.d-3);
        for(int r=0;r<3;++r){int rx=x+r*2;g.set(rx,y,0,bone);g.set(rx,y,1,bone*0.95f);g.set(rx,y+1,2,bone);g.set(rx,y+2,1,bone*0.9f);}
    }
    if(rng.chance(0.4f))smallSkull(g,rng,rng.range(0,g.w-3),rng.range(0,g.d-3),0);
    return g;
}
Grid skull(Rng &rng) {
    Grid g(7,8,6);
    float cx=3,cy=4,cz=2.4f,rx=2.5f+rng.unit()*0.4f,ry=3.1f+rng.unit()*0.4f,rz=2.5f+rng.unit()*0.3f;
    bool jaw=rng.chance(0.6f);
    for(int x=0;x<g.w;++x)for(int y=0;y<g.d;++y)for(int z=0;z<g.h;++z) {
        float dx=(x+0.5f-cx)/rx,dy=(y+0.5f-cy)/ry,dz=(z+0.5f-cz)/rz;
        if(dx*dx+dy*dy+dz*dz>1)continue;
        if(z==0&&y<3&&!jaw)continue;
        if(z==0&&std::abs(x+0.5f-cx)>1.6f&&y<4)continue;
        g.set(x,y,z,jitter(rng,bone*(0.82f+0.06f*z),0.05f));
    }
    // The face looks along -y: sockets, nose, teeth.
    auto front=[&](int x,int z){for(int y=0;y<g.d;++y)if(g.get(x,y,z)>=0)return y;return -1;};
    Rgb hole={0.09f,0.06f,0.05f};
    // Sockets two voxels tall and deep, so they read from a distance.
    for(int sx:{-1,1})for(int z=2;z<=3;++z){int x=(int)cx+sx,y=front(x,z);if(y>=0){g.set(x,y,z,hole);if(g.get(x,y+1,z)>=0)g.set(x,y+1,z,hole);}}
    {int x=(int)cx,z=1,y=front(x,z);if(y>=0)g.set(x,y,z,hole);}
    if(jaw)for(int x=(int)cx-1;x<=(int)cx+1;++x){int z=0,y=front(x,z);if(y>=0)g.set(x,y,z,(x&1)?bone*1.1f:boneDark);}
    if(rng.chance(0.3f)){int z=g.h-1;for(int y=2;y<6;++y){int x=(int)cx+((y&1)?0:1);for(int k=z;k>=0;--k)if(g.get(x,y,k)>=0){g.set(x,y,k,boneDark*0.8f);break;}}}
    return g;
}
Grid candles(Rng &rng,std::set<int> &glow) {
    Grid g(10,10,9);
    int n=rng.range(2,4);
    std::vector<std::array<int,3>> placed;
    for(int i=0;i<n;++i) {
        int s=i==0?2:rng.range(1,2),height=i==0?rng.range(5,7):rng.range(3,6);
        int x=0,y=0;bool ok=false;
        for(int t=0;t<12&&!ok;++t) {
            x=rng.range(1,g.w-s-1);y=rng.range(1,g.d-s-1);ok=true;
            for(auto &p:placed)if(x<p[0]+p[2]+1&&p[0]<x+s+1&&y<p[1]+p[2]+1&&p[1]<y+s+1)ok=false;
        }
        if(!ok)continue;
        placed.push_back({x,y,s});
        Rgb c=jitter(rng,wax,0.06f);
        for(int a=0;a<s;++a)for(int b=0;b<s;++b)for(int k=0;k<height;++k)g.set(x+a,y+b,k,c*(k==height-1?1.06f:0.92f+0.02f*k));
        // Drips down the side and a puddle of wax at the foot.
        int drips=rng.range(0,2);
        for(int d=0;d<drips;++d){int side=rng.range(0,3),k=rng.range(0,height-2);int dx=side==0?-1:side==1?s:rng.range(0,s-1),dy=side==2?-1:side==3?s:rng.range(0,s-1);g.set(x+dx,y+dy,k,c*0.95f);}
        for(int a=-1;a<=s;++a)for(int b=-1;b<=s;++b)if((a<0||a>=s||b<0||b>=s)&&rng.chance(0.4f))g.set(x+a,y+b,0,c*0.85f);
        // Flame: one or two glowing voxels.
        int fx=x+(s>1?rng.range(0,1):0),fy=y+(s>1?rng.range(0,1):0);
        Rgb flame={1.0f,0.74f,0.28f},core={1.0f,0.92f,0.55f};
        g.set(fx,fy,height,flame,true);glow.insert(g.get(fx,fy,height)&255);
        if(height>=5&&height+1<g.h){g.set(fx,fy,height+1,core,true);glow.insert(g.get(fx,fy,height+1)&255);}
    }
    return g;
}
Grid bolts(Rng &rng) {
    Grid g(10,10,2);
    int n=rng.range(4,7);
    for(int i=0;i<n;++i) {
        int x=rng.range(0,g.w-3),y=rng.range(0,g.d-3);Rgb c=jitter(rng,steel*(rng.chance(0.3f)?0.7f:1.0f),0.1f);
        switch(rng.range(0,2)) {
        case 0: for(int a=0;a<2;++a)for(int b=0;b<2;++b)g.set(x+a,y+b,0,c*((a+b)==1?1.1f:0.9f));break; // nut
        case 1: {bool along=rng.chance(0.5f);for(int k=0;k<3;++k)g.set(x+(along?k:0),y+(along?0:k),0,c*(k==0?1.15f:0.9f));
                 g.set(x+(along?0:1),y+(along?1:0),0,c*1.1f);break;} // bolt with a head
        default: {Rgb p=jitter(rng,rust,0.1f);for(int a=0;a<3;++a)for(int b=0;b<2;++b)g.set(x+a,y+b,0,p*(a==1?1.0f:0.85f));
                 if(rng.chance(0.5f))g.set(x+2,y,1,p);} // bent bit of plate
        }
    }
    return g;
}
Grid can(Rng &rng) {
    Grid g(7,5,3);
    // Greys only: brown or olive boxes could pass for ammo.
    static const Rgb colors[3]={{0.34f,0.37f,0.42f},{0.44f,0.44f,0.45f},{0.26f,0.27f,0.30f}};
    Rgb c=jitter(rng,colors[rng.range(0,2)],0.08f);
    int length=rng.range(4,5);
    for(int x=1;x<1+length;++x)for(int y=1;y<4;++y)for(int z=0;z<2;++z) {
        if(z==1&&(y==1||y==3)&&rng.chance(0.5f))continue; // crushed flat
        bool rim=x==1||x==length;
        g.set(x,y,z,rim?steel*1.05f:c*(z==1?1.05f:0.88f));
    }
    if(rng.chance(0.5f))g.clear(1+length/2,2,1); // the dent
    return g;
}
Grid canister(Rng &rng) {
    bool lying=rng.chance(0.4f);
    int height=rng.range(6,8);
    static const Rgb colors[3]={{0.33f,0.37f,0.43f},{0.42f,0.42f,0.43f},{0.28f,0.29f,0.32f}};
    Rgb c=jitter(rng,colors[rng.range(0,2)],0.06f);
    Grid g(lying?height+1:6,6,lying?6:height+1);
    int dentAt=rng.range(2,height-3),dentSide=rng.range(0,3);
    for(int k=0;k<height;++k)for(int a=0;a<5;++a)for(int b=0;b<5;++b) {
        float da=a-2.0f,db=b-2.0f;if(da*da+db*db>5.6f)continue;
        bool band=k==1||k==height-2,cap=k==height-1;
        Rgb v=cap?c*1.1f:band?c*0.75f:c*(0.9f+0.05f*(b<2));
        bool dent=k>=dentAt&&k<=dentAt+1&&((dentSide==0&&a==0)||(dentSide==1&&a==4)||(dentSide==2&&b==0)||(dentSide==3&&b==4));
        if(dent)continue;
        if(lying)g.set(k,b,a,v);else g.set(a,b,k,v);
    }
    if(!lying)g.set(2,2,height,steel*0.6f); // valve
    return g;
}
Grid coil(Rng &rng) {
    Grid g(11,11,3);
    float radius=rng.range(3,4)+0.2f;
    Rgb c=rng.chance(0.25f)?Rgb{0.30f,0.08f,0.06f}:Rgb{0.13f,0.13f,0.14f};
    for(int loop=0;loop<2;++loop) {
        float ox=5+loop*0.8f,oy=5;
        for(int x=0;x<g.w;++x)for(int y=0;y<g.d;++y) {
            float d=std::hypot(x+0.5f-ox,y+0.5f-oy);
            if(std::abs(d-radius)>0.55f)continue;
            if(loop==1&&y<5)continue;
            g.set(x,y,loop,jitter(rng,c,0.15f));
        }
    }
    int y=rng.range(1,3);for(int x=0;x<4;++x)g.set(x,y,0,c*0.9f);
    return g;
}
Grid flesh(Rng &rng) {
    Grid g(10,10,4);
    int n=rng.range(3,5);
    for(int i=0;i<n;++i) {
        float rx=1+rng.unit()*1.3f,ry=1+rng.unit()*1.3f,rz=0.8f+rng.unit()*0.8f;
        float cx=rx+rng.unit()*(g.w-2*rx),cy=ry+rng.unit()*(g.d-2*ry);
        int z0=g.top((int)cx,(int)cy,(int)cx,(int)cy);if(z0>=g.h-1)continue;
        float cz=z0+rz*0.5f;
        for(int x=0;x<g.w;++x)for(int y=0;y<g.d;++y)for(int z=z0;z<g.h;++z) {
            float dx=(x+0.5f-cx)/rx,dy=(y+0.5f-cy)/ry,dz=(z+0.5f-cz)/rz;
            if(dx*dx+dy*dy+dz*dz>1)continue;
            Rgb v=mixRgb(fleshRed,fleshPink,std::clamp((z-z0)/2.0f+rng.unit()*0.4f,0.0f,1.0f));
            g.set(x,y,z,jitter(rng,v,0.1f));
        }
    }
    for(int i=0;i<rng.range(0,2);++i){int x=rng.range(1,g.w-2),y=rng.range(1,g.d-2);g.set(x,y,g.top(x,y,x,y),bone);}
    for(int i=0;i<6;++i){int x=rng.range(0,g.w-1),y=rng.range(0,g.d-1);if(g.get(x,y,0)<0)g.set(x,y,0,{0.28f,0.02f,0.02f});}
    return g;
}
Grid stalagmite(Rng &rng,Rgb base) {
    Grid g(9,9,13);
    int height=rng.range(6,12);float r0=2.2f+rng.unit()*1.4f;
    auto stump=[&](float cx,float cy,int h,float r) {
        for(int z=0;z<h;++z) {
            float rz=r*std::pow(1-z/(h+0.5f),0.85f)+0.35f;
            for(int x=0;x<g.w;++x)for(int y=0;y<g.d;++y) {
                float d=std::hypot(x+0.5f-cx,y+0.5f-cy);
                if(d>rz+(hashUnit(x*31+y,z,rng.s)-0.5f)*0.7f)continue;
                g.set(x,y,z,jitter(rng,base*(0.7f+0.45f*z/h),0.08f));
            }
        }
    };
    stump(4.5f,4.5f,height,r0);
    if(rng.chance(0.35f))stump(4.5f+(rng.chance(0.5f)?2.6f:-2.6f),4.5f+(rng.unit()-0.5f)*3,std::max(3,height/2),r0*0.55f);
    stones(g,rng,base*0.85f,rng.range(1,3),1);
    return g;
}
#include "detail_props_research.inc"
Grid stoneModel(int kind,Rng &rng,int color); // [personal] detail_props_stone.inc

// A built model: the voxel mesh (doomvoxel's greedy faces), its palette atlas,
// where it stands (pivot at the bottom centre) and how far it reaches.
struct PropModel {
    int key=0;doomvoxel::Model model;std::set<int> glow;float radius=0,height=0;bool tall=false;
};
std::vector<std::unique_ptr<PropModel>> models;   // never shrinks: keys stay bound to one mesh
std::map<uint64_t,int> modelIndex;

// The grid as a KVX (one slab per visible voxel), then doomvoxel::decode,
// which meshes the visible faces into merged quads with a palette atlas.
doomvoxel::Model meshGrid(const Grid &g) {
    std::vector<uint8_t> data(28);
    auto put32=[&](size_t at,uint32_t v){for(int i=0;i<4;++i)data[at+i]=uint8_t(v>>(8*i));};
    put32(4,(uint32_t)g.w);put32(8,(uint32_t)g.d);put32(12,(uint32_t)g.h);
    put32(16,(uint32_t)(g.w*128));put32(20,(uint32_t)(g.d*128));put32(24,(uint32_t)(g.h*256));
    size_t xoff=data.size();data.resize(xoff+(size_t)(g.w+1)*4);
    size_t xyoff=data.size();data.resize(xyoff+(size_t)g.w*(g.d+1)*2);
    std::vector<uint8_t> slabs;
    for(int x=0;x<g.w;++x) {
        put32(xoff+4*x,(uint32_t)(xyoff-28+(size_t)g.w*(g.d+1)*2+slabs.size()));
        size_t columnStart=slabs.size();
        for(int y=0;y<g.d;++y) {
            size_t q=xyoff+((size_t)x*(g.d+1)+y)*2;uint16_t rel=(uint16_t)(slabs.size()-columnStart);data[q]=uint8_t(rel);data[q+1]=uint8_t(rel>>8);
            for(int kz=0;kz<g.h;++kz) { // KVX z runs down
                int z=g.h-1-kz,v=g.get(x,y,z);if(v<0)continue;
                uint8_t vis=0;
                if(g.get(x-1,y,z)<0)vis|=1;if(g.get(x+1,y,z)<0)vis|=2;
                if(g.get(x,y-1,z)<0)vis|=4;if(g.get(x,y+1,z)<0)vis|=8;
                if(g.get(x,y,z+1)<0)vis|=16;if(z>0&&g.get(x,y,z-1)<0)vis|=32;
                if(!vis)continue;
                slabs.push_back((uint8_t)kz);slabs.push_back(1);slabs.push_back(vis);slabs.push_back((uint8_t)(v&255));
            }
        }
        size_t q=xyoff+((size_t)x*(g.d+1)+g.d)*2;uint16_t rel=(uint16_t)(slabs.size()-columnStart);data[q]=uint8_t(rel);data[q+1]=uint8_t(rel>>8);
    }
    put32(xoff+4*g.w,(uint32_t)(xyoff-28+(size_t)g.w*(g.d+1)*2+slabs.size()));
    data.insert(data.end(),slabs.begin(),slabs.end());
    put32(0,(uint32_t)(data.size()-4));
    // The palette is PLAYPAL itself, so atlas texels are WAD palette indices.
    const byte *pal=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
    for(int i=0;i<768;++i)data.push_back(uint8_t(pal[i]>>2));
    while(data.size()<800)data.insert(data.end()-768,0);
    return doomvoxel::decode(data);
}
Rgb loud(int kind) {
    static const Rgb colors[K_RESEARCH]={{1,0,1},{1,0,1},{1,0.3f,0.8f},{0,1,1},{0,1,1},{0,0.8f,1},{1,1,0},{0,1,0},{0,1,0},{0.3f,1,0.3f},{0,1,0},{1,0,0},{1,0.5f,0}};
    if(kind>=K_STONE) { // [personal] stone debris: lime, olive, sand, violet, salmon
        static const Rgb stone[K_COUNT-K_STONE]={{0.75f,1,0.2f},{0.45f,0.75f,0.1f},{1,0.9f,0.5f},{0.8f,0.5f,1},{1,0.6f,0.55f}};
        return stone[kind-K_STONE];
    }
    if(kind>=K_RESEARCH)return kind==K_GLASSWARE?Rgb{0.3f,0.5f,1}:kind==K_CASINGS?Rgb{1,0.85f,0.4f}:Rgb{1,1,1}; // research clutter: blue glass, gold casings, white
    return colors[kind];
}
int modelFor(int kind,int variant,int color,bool debug) {
    uint64_t signature=(uint64_t)kind<<40|(uint64_t)variant<<32|(uint64_t)(uint32_t)color<<1|(debug?1u:0u);
    auto found=modelIndex.find(signature);if(found!=modelIndex.end())return found->second;
    Rgb base=paletteRgb(color&255);
    Rng rng{hash32((uint32_t)kind*0x9e3779b9u^(uint32_t)variant*0x85ebca6bu^(uint32_t)color*0xc2b2ae35u)};
    std::set<int> glow;
    Grid g=[&]{
        switch(kind) {
        case K_PEBBLES: return pebbles(rng,base);
        case K_CHUNKS: return chunks(rng,base);
        case K_CONCRETE: return concrete(rng,base);
        case K_BONE: return boneSingle(rng);
        case K_BONEPILE: return bonePile(rng);
        case K_SKULL: return skull(rng);
        case K_CANDLES: return candles(rng,glow);
        case K_BOLTS: return bolts(rng);
        case K_CAN: return can(rng);
        case K_CANISTER: return canister(rng);
        case K_COIL: return coil(rng);
        case K_FLESH: return flesh(rng);
        case K_GLASSWARE: return glassware(rng);
        case K_BINDER: return binder(rng);
        case K_KEYBOARD: return keyboard(rng);
        case K_MONITOR: return monitor(rng);
        case K_CARTRIDGE: return cartridges(rng);
        case K_STOOL: return stool(rng);
        case K_CRATEBITS: return crateBits(rng);
        case K_CASINGS: return casings(rng);
        case K_WIRES: return wires(rng);
        case K_PAPERBALL: return paperBall(rng);
        case K_COBBLE: case K_STONEPILE: case K_GRAVEL: case K_BOULDER: case K_FRESH: return stoneModel(kind,rng,color);
        default: return stalagmite(rng,base);
        }
    }();
    if(debug)for(auto &v:g.c)if(v>=0&&!(v&0x100)) {
        Rgb c=paletteRgb(v&255);float l=0.299f*c.r+0.587f*c.g+0.114f*c.b;
        v=(int16_t)paletteIndex(loud(kind)*std::clamp(0.55f+l*1.2f,0.4f,1.0f));
    }
    auto model=std::make_unique<PropModel>();
    model->model=meshGrid(g);model->glow=glow;
    model->key=keyBase-(int)models.size();
    // Reach: the half diagonal of the occupied footprint, height of the tallest voxel.
    int x0=g.w,x1=-1,y0=g.d,y1=-1,z1=-1;
    for(int x=0;x<g.w;++x)for(int y=0;y<g.d;++y)for(int z=0;z<g.h;++z)if(g.get(x,y,z)>=0){x0=std::min(x0,x);x1=std::max(x1,x);y0=std::min(y0,y);y1=std::max(y1,y);z1=std::max(z1,z);}
    float cx=g.w*0.5f,cy=g.d*0.5f;
    float hx=std::max(cx-x0,x1+1-cx),hy=std::max(cy-y0,y1+1-cy);
    model->radius=std::hypot(hx,hy);model->height=(float)(z1+1);model->tall=model->height>6;
    models.push_back(std::move(model));
    modelIndex[signature]=(int)models.size()-1;
    return (int)models.size()-1;
}
void ensureImage(PropModel &m) {
    if(images.count(m.key))return;
    const auto &t=m.model.texels;
    std::vector<byte> pixels(t.size()),normals(t.size());
    for(size_t i=0;i+1<t.size();i+=2) {
        pixels[i]=t[i];pixels[i+1]=255;
        // Flames glow like voxel monsters' eyes (eyeGlow: both channels full).
        normals[i]=normals[i+1]=m.glow.count(t[i])?255:128;
    }
    images.emplace(m.key,upload(m.model.texWidth,std::max(1,m.model.texHeight),pixels.data(),0,0,nullptr,normals.data()));
}

// ---- Placement ---------------------------------------------------------------------
struct Prop { float x,y,yaw; int sector,kind,variant,color; int model[2]={-1,-1}; };
std::vector<Prop> props;
unsigned builtLevel=~0u;int builtKey=-1;

uint32_t fnv(uint32_t h,const unsigned char *p,size_t n) {for(size_t i=0;i<n;++i){h^=p[i];h*=16777619u;}return h;}
// Same identity as autodetail.cpp: FNV-1a over the map's lumps.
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
bool keyType(int t) {return t==5||t==6||t==13||t==38||t==39||t==40;}
bool corpseType(int t) {return t==10||t==12||t==15||(t>=18&&t<=22)||t==24;}
bool goreType(int t) {return (t>=25&&t<=28)||(t>=49&&t<=53)||(t>=59&&t<=63);}
bool doorSpecial(int s) {return s==1||s==26||s==27||s==28||(s>=31&&s<=34)||s==117||s==118;}
bool teleportSpecial(int s) {return s==39||s==97||s==125||s==126;}
bool damagingSector(int special) {return special==4||special==5||special==7||special==11||special==16;}

unsigned stoneSettingsKey(); // [personal] detail_props_stone.inc
float stoneAmount();
int settingsKey() {return (int)(((settings.detailProps?1+(int)std::lround(std::clamp(settings.detailPropsAmount,0.0f,3.0f)*100):0)+1000*(int)std::lround(researchClutterAmount()*100))^(stoneSettingsKey()*2654435761u));}

struct Keep { float x,y,low,tall; };
struct Builder {
    uint32_t seed;float amount;
    std::vector<char> eligible;std::vector<float> sectorHell;float mapHell=0;
    std::vector<Keep> keeps;std::vector<int> specialLines;
    std::array<int,K_COUNT> counts{};size_t cap=0,researchCap=0,researchPlaced=0,stoneCap=0,stonePlaced=0;std::array<int,7> fails{};

    // The hell share of an area, from the shared corruption gradient
    // (corruption.cpp): nothing in a clean base, 1 from C 0.9 up.
    float hellAt(int sector) const {return std::clamp((sectorCorruption(sector)-0.15f)/0.75f,0.0f,1.0f);}
    int colorFor(Rgb c) {
        // Bucket the surface colour (4 levels a channel), keeping the model count small.
        auto q=[](float v){return (std::clamp((int)(v*4),0,3)*2+1)/8.0f;};
        Rgb dim={q(c.r)*0.9f,q(c.g)*0.9f,q(c.b)*0.9f};
        return paletteIndex(dim);
    }
    // Tries a prop at (x,y) in sector; false (nothing placed) when any rule fails.
    bool place(int kind,float x,float y,int sector,uint32_t h,int color=0) {
        bool research=kind>=K_RESEARCH&&kind<K_STONE,stone=kind>=K_STONE;
        if((research?researchPlaced>=researchCap:stone?stonePlaced>=stoneCap:props.size()-researchPlaced-stonePlaced>=cap)||sector<0||sector>=numsectors||!eligible[sector]){++fails[0];return false;}
        int variant=(int)(hash32(h^0x5bd1e995u)%variants);
        if(kind!=K_PEBBLES&&kind!=K_CHUNKS&&kind!=K_CONCRETE&&kind!=K_STALAGMITE&&!stone)color=0;
        const PropModel &m=*models[modelFor(kind,variant,color,false)];
        const sector_t &s=sectors[sector];
        if(units(s.ceilingheight-s.floorheight)<m.height+40){++fails[1];return false;}
        if((int)(R_PointInSubsector((fixed_t)(x*FRACUNIT),(fixed_t)(y*FRACUNIT))->sector-sectors)!=sector){++fails[2];return false;}
        // Clear of every line (it must not poke through walls or hang over steps)
        // and well away from switches, doors, lifts and teleporters.
        for(int i=0;i<numlines;++i) {
            const line_t &l=lines[i];
            // Splits across one level floor (light sectors) are not edges.
            bool level=l.frontsector&&l.backsector&&l.frontsector->floorheight==l.backsector->floorheight&&!l.special&&
                eligible[l.frontsector-sectors]&&eligible[l.backsector-sectors]&&!(l.flags&ML_BLOCKING);
            if(level)continue;
            float d=segmentDistance(x,y,units(l.v1->x),units(l.v1->y),units(l.v2->x),units(l.v2->y));
            if(d<m.radius+1){++fails[3];return false;}
            if(l.special&&d<64+m.radius*0.5f){++fails[4];return false;}
        }
        for(const Keep &k:keeps)if(std::hypot(k.x-x,k.y-y)<(m.tall?k.tall:k.low)+m.radius*0.5f){++fails[5];return false;}
        for(const Prop &p:props) {
            float d=std::hypot(p.x-x,p.y-y);
            if(d<m.radius+12||(p.kind==kind&&d<40)){++fails[6];return false;}
        }
        Prop p{x,y,unitOf(hash32(h^0x27d4eb2fu))*2*(float)doomPi,sector,kind,variant,color};
        props.push_back(p);++counts[kind];researchPlaced+=research;stonePlaced+=stone;return true;
    }
};
#include "detail_props_stone.inc"

void build() {
    props.clear();
    if(numsectors<=0)return;
    Builder b;
    b.amount=settings.detailProps?std::clamp(settings.detailPropsAmount,0.0f,3.0f):0.0f;
    const float ramount=researchClutterAmount();
    if(b.amount<=0&&ramount<=0&&stoneAmount()<=0)return;
    b.researchCap=(size_t)std::lround(90*ramount);
    int lump=mapLump();
    b.seed=mapHash(lump)^0x7a3c91e5u;
    b.cap=(size_t)std::lround(100+170*std::min(b.amount,2.0f));
    // -detailpropsgallery: every kind in three variants in rows before the
    // first player start, ignoring the rules (to look at the models).
    if(M_CheckParm((char*)"-detailpropsgallery")) {
        for(const MapThing &t:mapThings(lump))if(t.type==1) {
            for(int k=0;k<K_COUNT;++k)for(int v=0;v<3;++v) {
                float x=t.x+(k-K_COUNT/2)*18.0f,y=t.y+90.0f+v*22.0f;
                int sector=int(R_PointInSubsector((fixed_t)(x*FRACUNIT),(fixed_t)(y*FRACUNIT))->sector-sectors);
                props.push_back({x,y,0.6f*v,sector,k,v,paletteIndex({0.45f,0.43f,0.40f})});
            }
            break;
        }
        return;
    }
    // Sectors: never in liquids, hazards, teleporters, doors, lifts or anything that moves.
    b.eligible.assign(numsectors,1);
    std::set<int> activeTags;
    for(int i=0;i<numlines;++i) {
        const line_t &l=lines[i];
        if(!l.special)continue;
        b.specialLines.push_back(i);
        if(l.tag)activeTags.insert(l.tag);
        if(doorSpecial(l.special)&&l.backsector)b.eligible[l.backsector-sectors]=0;
        if(teleportSpecial(l.special)){if(l.frontsector)b.eligible[l.frontsector-sectors]=0;if(l.backsector)b.eligible[l.backsector-sectors]=0;}
    }
    for(int i=0;i<numsectors;++i) {
        const sector_t &s=sectors[i];
        PropClass floor=flatClass(s.floorpic);
        bool liquid=(size_t)i<sectorMist.size()&&sectorMist[i].liquid;
        if(liquid||s.floorpic==skyflatnum||damagingSector(s.special)||s.specialdata||(s.tag&&activeTags.count(s.tag))||
           floor.cat==CAT_LIQUID||floor.cat==CAT_TELEPORT||floor.cat==CAT_NOPROP||(floor.flags&PF_DAMAGING)||
           units(s.ceilingheight-s.floorheight)<48)b.eligible[i]=0;
    }
    // Themes: wall classes weighted by length, per sector and for the whole map.
    std::vector<float> hell(numsectors,0),tech(numsectors,0);float mapHellSum=0,mapTechSum=0;
    for(int i=0;i<numlines;++i) {
        const line_t &l=lines[i];
        float length=std::hypot(units(l.dx),units(l.dy));
        for(int side=0;side<2;++side) {
            if(l.sidenum[side]<0)continue;
            const side_t &sd=sides[l.sidenum[side]];
            int sector=int(sd.sector-sectors);
            for(int texture:{sd.midtexture,sd.bottomtexture,sd.toptexture}) {
                PropClass c=textureClass(texture);
                // Trims, doors and lights do not vote (as in texture-classes.json's themes).
                if(c.cat==CAT_NOPROP||!strncmp(c.name,"SUPPORT",7)||!strcmp(c.name,"METAL")||!strcmp(c.name,"BROWNHUG")||!strncmp(c.name,"LITE",4))continue;
                float hv=(c.cat==CAT_HELL||c.cat==CAT_FLESH||(c.flags&PF_HELLTAG))?length:c.cat==CAT_ROCK?length*0.4f:0;
                float tv=c.cat==CAT_TECH?length:c.cat==CAT_METAL?length*0.6f:0;
                if(c.flags&PF_CORRUPT)hv+=length*0.3f;
                hell[sector]+=hv;tech[sector]+=tv;mapHellSum+=hv;mapTechSum+=tv;
            }
        }
    }
    b.sectorHell.assign(numsectors,0);
    for(int i=0;i<numsectors;++i) {
        PropClass floor=flatClass(sectors[i].floorpic);
        if(floor.cat==CAT_HELL||floor.cat==CAT_FLESH||(floor.flags&PF_HELLTAG)){hell[i]+=128;mapHellSum+=128;}
        if(floor.cat==CAT_TECH){tech[i]+=128;mapTechSum+=128;}
        b.sectorHell[i]=hell[i]/(hell[i]+tech[i]+32);
    }
    b.mapHell=0; // for the log: the mean of hellAt (the shared gradient)
    for(int i=0;i<numsectors;++i)b.mapHell+=b.hellAt(i)/numsectors;
    // Keep-clear zones from the map's things.
    std::unordered_map<int,int> byEd;
    for(int i=0;i<NUMMOBJTYPES;++i)if(mobjinfo[i].doomednum>0)byEd[mobjinfo[i].doomednum]=i;
    std::vector<MapThing> things=mapThings(lump);
    for(const MapThing &t:things) {
        float x=(float)t.x,y=(float)t.y;
        if(keyType(t.type)){b.keeps.push_back({x,y,128,128});continue;}
        if((t.type>=1&&t.type<=4)||t.type==11||t.type==14){b.keeps.push_back({x,y,64,64});continue;}
        auto found=byEd.find(t.type);if(found==byEd.end())continue;
        const mobjinfo_t &info=mobjinfo[found->second];
        float radius=units(info.radius);
        if(info.flags&MF_SPECIAL)b.keeps.push_back({x,y,64,64});
        else if(info.flags&MF_COUNTKILL)b.keeps.push_back({x,y,radius+8,std::max(48.0f,radius+16)});
        else if(info.flags&MF_SOLID)b.keeps.push_back({x,y,radius+8,radius+8});
        else b.keeps.push_back({x,y,14,14});
    }
    auto sectorAt=[](float x,float y){return int(R_PointInSubsector((fixed_t)(x*FRACUNIT),(fixed_t)(y*FRACUNIT))->sector-sectors);};
    auto pickBones=[](uint32_t h){float u=unitOf(h);return u<0.3f?K_SKULL:u<0.65f?K_BONEPILE:K_BONE;};
    auto pickTech=[](uint32_t h){float u=unitOf(h);return u<0.35f?K_BOLTS:u<0.55f?K_CAN:u<0.75f?K_CANISTER:K_COIL;};
    // Around things first: they mean the most.
    for(size_t n=0;n<things.size();++n) {
        const MapThing &t=things[n];
        if(t.flags&16)continue; // multiplayer only
        uint32_t h=hash32(b.seed^(uint32_t)(t.x*73856093)^(uint32_t)(t.y*19349663)^(uint32_t)t.type*0x9e3779b9u);
        int sector=sectorAt((float)t.x,(float)t.y);
        if(sector<0||sector>=numsectors||!b.eligible[sector])continue;
        float hellish=b.hellAt(sector);
        int kind=-1;float p=0,reach=0;
        auto found=byEd.find(t.type);
        float own=found!=byEd.end()?units(mobjinfo[found->second].radius):16;
        if(corpseType(t.type)||goreType(t.type)) {p=0.55f;kind=hellish>0.35f?pickBones(h>>3):K_FLESH;reach=own+12;}
        else if(t.type==29||t.type==34||t.type==35) {p=0.6f;kind=K_CANDLES;reach=own+12;}
        else if((t.type>=44&&t.type<=46)||(t.type>=55&&t.type<=57)||t.type==36||t.type==37||t.type==41||t.type==42) {
            if(hellish>0.3f){p=0.35f;kind=unitOf(h>>5)<0.6f?K_CANDLES:pickBones(h>>3);reach=own+14;}
        }
        else if(t.type==48||t.type==2028||t.type==85||t.type==86) {p=0.4f;kind=pickTech(h>>3);reach=own+14;}
        else if(t.type==47) {p=0.6f;kind=K_STALAGMITE;reach=own+12;}
        if(kind<0||unitOf(h)>=std::min(1.0f,p*b.amount))continue;
        int color=0;
        if(kind==K_STALAGMITE){const auto &f=averageColor(lumpImage(firstflat+flattranslation[sectors[sector].floorpic],true));color=b.colorFor({f[0],f[1],f[2]});}
        for(int attempt=0;attempt<4;++attempt) {
            uint32_t ha=hash32(h+(uint32_t)attempt*0x632be5abu);
            float angle=unitOf(ha)*2*(float)doomPi,dist=reach+8+unitOf(ha>>7)*18;
            float x=t.x+std::cos(angle)*dist,y=t.y+std::sin(angle)*dist;
            if(b.place(kind,x,y,sectorAt(x,y),ha,color))break;
        }
    }
    // [personal] Research clutter: spent casings by dead and living soldiers.
    const std::vector<ResearchSector> &rooms=researchSectors();
    auto roomScore=[&](int s){return s>=0&&s<(int)rooms.size()?rooms[s].score:0.0f;};
    if(ramount>0)for(const MapThing &t:things) {
        if(t.flags&16)continue;
        bool corpse=t.type==10||t.type==12||t.type==15||t.type==18||t.type==19,soldier=t.type==3004||t.type==9||t.type==65;
        if(!corpse&&!soldier)continue;
        int sector=sectorAt((float)t.x,(float)t.y);
        if(sector<0||sector>=numsectors||!b.eligible[sector])continue;
        uint32_t h=hash32(b.seed^(uint32_t)(t.x*73856093)^(uint32_t)(t.y*19349663)^0xca5e5u);
        if(unitOf(h)>=std::min(1.0f,(corpse?0.5f:0.2f)*(0.35f+0.65f*roomScore(sector))*ramount))continue;
        for(int attempt=0;attempt<5;++attempt) {
            uint32_t ha=hash32(h+(uint32_t)attempt*0x632be5abu);
            float angle=unitOf(ha)*2*(float)doomPi,dist=(soldier?40:22)+unitOf(ha>>7)*24;
            float x=t.x+std::cos(angle)*dist,y=t.y+std::sin(angle)*dist;
            if(b.place(K_CASINGS,x,y,sectorAt(x,y),ha))break;
        }
    }
    // Candle groups along the edges of pentagram floors.
    for(int i=0;i<numsectors;++i) {
        if(!b.eligible[i]||!(flatClass(sectors[i].floorpic).flags&PF_PENTAGRAM))continue;
        int placed=0;
        for(int j=0;j<sectors[i].linecount&&placed<6;++j) {
            const line_t &l=*sectors[i].lines[j];
            float ax=units(l.v1->x),ay=units(l.v1->y),dx=units(l.dx),dy=units(l.dy),length=std::hypot(dx,dy);
            if(length<40)continue;
            uint32_t h=hash32(b.seed^(uint32_t)(int(&l-lines)*0x85ebca6bu)^0xc0ffee11u);
            if(unitOf(h)>=std::min(1.0f,0.5f*b.amount))continue;
            float nx=dy/length,ny=-dx/length;if(l.frontsector!=&sectors[i]){nx=-nx;ny=-ny;}
            float t=0.3f+0.4f*unitOf(h>>8),depth=12+unitOf(h>>16)*6;
            if(b.place(K_CANDLES,ax+dx*t+nx*depth,ay+dy*t+ny*depth,i,h))++placed;
        }
    }
    // Along wall feet and in corners, by the wall's class and the area's theme.
    std::vector<std::vector<int>> atVertex(numvertexes);
    for(int i=0;i<numlines;++i){atVertex[lines[i].v1-vertexes].push_back(i);atVertex[lines[i].v2-vertexes].push_back(i);}
    struct Slot { int line,side,k; };
    std::vector<Slot> slots;
    for(int i=0;i<numlines;++i)for(int side=0;side<2;++side) {
        const line_t &l=lines[i];
        if(l.sidenum[side]<0||l.special)continue;
        float length=std::hypot(units(l.dx),units(l.dy));
        for(int k=0;k<std::max(1,(int)(length/32));++k)slots.push_back({i,side,k});
    }
    // Visit slots in a hashed order, so the cap does not favour low line numbers.
    std::sort(slots.begin(),slots.end(),[&](const Slot &a,const Slot &c){
        return hash32(b.seed^(uint32_t)(a.line*4+a.side)*0x9e3779b9u^(uint32_t)a.k*0x85ebca6bu)<hash32(b.seed^(uint32_t)(c.line*4+c.side)*0x9e3779b9u^(uint32_t)c.k*0x85ebca6bu);});
    for(const Slot &slot:slots) {
        const line_t &l=lines[slot.line];
        const side_t &sd=sides[l.sidenum[slot.side]];
        int sector=int(sd.sector-sectors);
        if(!b.eligible[sector])continue;
        const sector_t *other=slot.side==0?l.backsector:l.frontsector;
        const sector_t &own=sectors[sector];
        int texture;
        if(!other)texture=sd.midtexture;
        else if(other->floorheight>=own.floorheight+24*FRACUNIT&&other->ceilingheight>other->floorheight)texture=sd.bottomtexture;
        else continue; // an opening (or a closed door), not a wall foot
        PropClass wall=textureClass(texture);
        if(wall.cat==CAT_NOPROP)continue;
        float ax=units(l.v1->x),ay=units(l.v1->y),dx=units(l.dx),dy=units(l.dy),length=std::hypot(dx,dy);
        if(length<16)continue;
        float ux=dx/length,uy=dy/length,nx=uy,ny=-ux; // the front side is on the right of v1 -> v2
        if(slot.side==1){nx=-nx;ny=-ny;}
        int slotsHere=std::max(1,(int)(length/32));
        // A concave corner at either end: another wall of this sector there heads into the room.
        bool corner=false;float cornerX=0,cornerY=0,alongSign=1;
        if(slot.k==0||slot.k==slotsHere-1) {
            bool start=slot.k==0;
            const vertex_t *v=start?l.v1:l.v2;
            for(int j:atVertex[v-vertexes]) {
                if(j==slot.line)continue;
                const line_t &o=lines[j];
                bool wallHere=!o.backsector||(o.frontsector==&own&&o.backsector->floorheight>=own.floorheight+24*FRACUNIT)||(o.backsector==&own&&o.frontsector->floorheight>=own.floorheight+24*FRACUNIT);
                if(!wallHere||(o.frontsector!=&own&&o.backsector!=&own))continue;
                const vertex_t *far=o.v1==v?o.v2:o.v1;
                float ex=units(far->x-v->x),ey=units(far->y-v->y);
                if(ex*nx+ey*ny>0.3f*std::hypot(ex,ey)){corner=true;cornerX=units(v->x);cornerY=units(v->y);alongSign=start?1:-1;break;}
            }
        }
        float hellish=b.hellAt(sector);
        // [personal] Research clutter at wall feet in labs and offices: by
        // computers keyboards, monitors, cartridges; elsewhere glassware,
        // binders, crumpled paper, stools, planks, wires.
        if(ramount>0&&roomScore(sector)>0.02f) {
            char name[9]={};if(texture>0)R_TextureName(texture,name);
            bool computer=!strncmp(name,"COMP",4)||!strncmp(name,"SPACEW",6)||!strcmp(name,"PLANET1"),crate=!strncmp(name,"CRAT",4);
            float p=(computer?0.30f:crate?0.08f:wall.cat==CAT_TECH||wall.cat==CAT_METAL?0.07f:0.03f)*roomScore(sector)*ramount*(corner?1.8f:1.0f);
            uint32_t hr=hash32(b.seed^(uint32_t)(slot.line*4+slot.side)*0x7feb352du^(uint32_t)slot.k*0x846ca68bu^0x3e5ea7c1u);
            if(unitOf(hr)<p) {
                float v=unitOf(hash32(hr^0x11u));
                int kind=computer?(v<0.25f?K_KEYBOARD:v<0.42f?K_MONITOR:v<0.62f?K_CARTRIDGE:v<0.77f?K_BINDER:v<0.9f?K_WIRES:K_GLASSWARE):
                         crate?(v<0.4f?K_CRATEBITS:v<0.6f?K_BINDER:v<0.8f?K_WIRES:K_PAPERBALL):
                         (v<0.2f?K_GLASSWARE:v<0.38f?K_BINDER:v<0.56f?K_PAPERBALL:v<0.66f?K_STOOL:v<0.74f?K_CRATEBITS:v<0.84f?K_WIRES:v<0.92f?K_CARTRIDGE:K_KEYBOARD);
                if(rooms[sector].burnt>0.5f&&(kind==K_BINDER||kind==K_PAPERBALL))kind=K_CRATEBITS;
                float radius=models[modelFor(kind,(int)(hash32(hr^0x5bd1e995u)%variants),0,false)]->radius;
                float depth=radius+2+unitOf(hr>>12)*8,x,y;
                if(corner) {
                    float along=radius+3+unitOf(hr>>9)*6;
                    x=cornerX+ux*alongSign*along+nx*depth;y=cornerY+uy*alongSign*along+ny*depth;
                } else {
                    float t=std::clamp(((slot.k+0.5f)*length/slotsHere+(unitOf(hr>>4)-0.5f)*14)/length,0.0f,1.0f);
                    x=ax+dx*t+nx*depth;y=ay+dy*t+ny*depth;
                }
                b.place(kind,x,y,sector,hr);
            }
        }
        float rubble=0.04f,bones=0,tech=0,fleshP=0,stump=0,candle=0;
        switch(wall.cat) {
        case CAT_STONE: case CAT_ROCK: case CAT_HELL: rubble*=1.6f;break;
        case CAT_TECH: rubble*=0.6f;break;
        case CAT_FLESH: rubble*=0.3f;break;
        case CAT_WOOD: rubble*=0.8f;break;
        default: break;
        }
        if(wall.flags&PF_RUBBLE)rubble*=1.5f;
        rubble*=1+1.6f*hellish;
        if(hellish>0.3f||(wall.flags&PF_BONES))bones=0.055f*hellish*((wall.flags&PF_BONES)?2.5f:1.0f)*(wall.cat==CAT_FLESH?1.5f:1.0f);
        if(wall.flags&PF_BONES)bones=std::max(bones,0.05f);
        if(hellish<0.5f){if(wall.cat==CAT_TECH)tech=0.05f;else if(wall.cat==CAT_METAL)tech=0.02f;}
        PropClass floor=flatClass(own.floorpic);
        if(wall.cat==CAT_FLESH||floor.cat==CAT_FLESH||(wall.flags&PF_FLESHTAG)||(floor.flags&PF_FLESHTAG))fleshP=0.06f;
        if((wall.cat==CAT_ROCK||(wall.flags&PF_CAVE)||(floor.flags&PF_CAVE))&&!other&&units(own.ceilingheight-own.floorheight)>=80)stump=0.04f;
        if((wall.flags&PF_SACRED)&&hellish>0.3f)candle=0.1f;
        float boost=corner?2.0f:1.0f;
        float weights[6]={rubble*boost,bones*(corner?1.5f:1.0f),tech,fleshP,stump*(corner?1.5f:1.0f),candle};
        float total=0;for(float &w:weights){w*=b.amount;total+=w;}
        if(total>0.6f){for(float &w:weights)w*=0.6f/total;total=0.6f;}
        uint32_t h=hash32(b.seed^(uint32_t)(slot.line*4+slot.side)*0x9e3779b9u^(uint32_t)slot.k*0x85ebca6bu^0x1b873593u);
        float u=unitOf(h);
        if(u>=total)continue;
        int group=0;for(float acc=weights[0];group<5&&u>=acc;acc+=weights[++group]){}
        uint32_t hk=hash32(h^0xe6546b64u);
        int kind;bool natural=wall.cat==CAT_ROCK||wall.cat==CAT_HELL||(wall.flags&PF_CAVE);
        switch(group) {
        case 0: {float v=unitOf(hk);kind=natural?(v<0.55f?K_PEBBLES:K_CHUNKS):(v<0.45f?K_PEBBLES:v<0.8f?K_CHUNKS:K_CONCRETE);break;}
        case 1: kind=pickBones(hk);break;
        case 2: kind=pickTech(hk);break;
        case 3: kind=K_FLESH;break;
        case 4: kind=K_STALAGMITE;break;
        default: kind=K_CANDLES;break;
        }
        int color=0;
        if(kind==K_PEBBLES||kind==K_CHUNKS||kind==K_CONCRETE||kind==K_STALAGMITE) {
            Rgb wallColor{0.5f,0.5f,0.5f};
            if(texture>0){const auto &a=averageColor(wallImage(texturetranslation[texture]));wallColor={a[0],a[1],a[2]};}
            if(own.floorpic!=skyflatnum){const auto &f=averageColor(lumpImage(firstflat+flattranslation[own.floorpic],true));wallColor=mixRgb(wallColor,{f[0],f[1],f[2]},0.3f);}
            color=b.colorFor(wallColor);
        }
        // Where along the wall, and how far out from it.
        int variant=(int)(hash32(hk^0x5bd1e995u)%variants);
        float radius=models[modelFor(kind,variant,kind==K_PEBBLES||kind==K_CHUNKS||kind==K_CONCRETE||kind==K_STALAGMITE?color:0,false)]->radius;
        float x,y;
        float jitterAlong=(unitOf(h>>4)-0.5f)*12,depth=radius+2+unitOf(h>>12)*5;
        if(corner) {
            float along=radius+3+unitOf(h>>9)*4;
            x=cornerX+ux*alongSign*along+nx*depth;y=cornerY+uy*alongSign*along+ny*depth;
        } else {
            float t=std::clamp(((slot.k+0.5f)*length/slotsHere+jitterAlong)/length,0.0f,1.0f);
            x=ax+dx*t+nx*depth;y=ay+dy*t+ny*depth;
        }
        b.place(kind,x,y,sector,hk,color);
    }
    stoneDebris(b,atVertex); // [personal]
    if(ramount>0) {
        std::string research;
        for(int k=K_RESEARCH;k<K_STONE;++k){research+=k>K_RESEARCH?", ":" ";research+=kindNames[k];research+=' ';research+=std::to_string(b.counts[k]);}
        fprintf(stderr,"3D research clutter (props): %zu of %zu:%s.\n",b.researchPlaced,b.researchCap,research.c_str());
    }
    std::string summary;
    for(int k=0;k<K_COUNT;++k)if(b.counts[k]){summary+=' ';summary+=kindNames[k];summary+='=';summary+=std::to_string(b.counts[k]);}
    if(M_CheckParm((char*)"-detailpropslog"))fprintf(stderr,"  %d of %d sectors eligible; rejected: cap/sector %d height %d outside %d wall %d special %d keep-clear %d spacing %d\n",(int)std::count(b.eligible.begin(),b.eligible.end(),1),numsectors,b.fails[0],b.fails[1],b.fails[2],b.fails[3],b.fails[4],b.fails[5],b.fails[6]);
    if(M_CheckParm((char*)"-detailpropslog"))for(const Prop &p:props)fprintf(stderr,"  prop %s v%d at %.0f %.0f sector %d\n",kindNames[p.kind],p.variant,p.x,p.y,p.sector);
    fprintf(stderr,"3D detail props: map hash %08x, hell %.2f, %zu props (%zu models):%s\n",b.seed^0x7a3c91e5u,b.mapHell,props.size(),models.size(),summary.c_str());
}
} // namespace

bool detailPropKey(int key) {return key<=keyBase&&key>keyBase-(int)models.size();}
std::vector<Vertex> detailPropMesh(int key) {
    std::vector<Vertex> result;
    if(!detailPropKey(key))return result;
    const PropModel &pm=*models[keyBase-key];const auto &m=pm.model;
    for(const auto &f:m.faces) {
        int u=(f.axis+1)%3,v=(f.axis+2)%3;Vertex q[4];
        for(int n=0;n<4;++n) {
            auto p=f.p;p[u]+=(n==1||n==2)?f.w:0;p[v]+=n>=2?f.h:0;
            q[n]={float(p[0]),float(p[1]),float(p[2]),float(f.tx+((n==1||n==2)?f.w:0)),float(f.ty+(n>=2?f.h:0)),0,0x80000000u};
            q[n].red=f.axis==0?float(f.sign):0;q[n].green=f.axis==1?float(f.sign):0;q[n].blue=f.axis==2?float(f.sign):0;
            // MODE_GROUNDED: strength and height above the floor (contact
            // darkening over the lowest dozen units, as on things' feet).
            q[n].sunU=0.75f;q[n].sunV=(m.pivot[2]-float(p[2]))*1.6f;
        }
        if(f.sign>0)quad(result,q[0],q[1],q[2],q[3]);else quad(result,q[3],q[2],q[1],q[0]);
    }
    return result;
}
void detailPropsDraw(const Uniforms &camera) {
    if(!(settings.detailProps||researchClutterAmount()>0||stoneAmount()>0)||gamestate!=GS_LEVEL||levelSerial!=r_levelserial||numsectors<=0)return;
    if(builtLevel!=r_levelserial||builtKey!=settingsKey()) {
        builtLevel=r_levelserial;builtKey=settingsKey();
        try {build();}catch(const std::exception &e){props.clear();fprintf(stderr,"3D detail props: %s\n",e.what());}
    }
    if(props.empty())return;
    bool debug=settings.autoDetailDebug!=0;
    float tanH=1/camera.projection[0],tanV=1/camera.projection[1];
    const float far=1280;
    for(Prop &p:props) {
        float dx=p.x-camera.eye[0],dy=p.y-camera.eye[1];
        if(dx*dx+dy*dy>far*far)continue;
        int &index=p.model[debug];
        if(index<0)index=modelFor(p.kind,p.variant,p.color,debug);
        PropModel &pm=*models[index];
        const sector_t *sector=&sectors[p.sector];
        float z=detailFloorZ(sector,p.x,p.y);
        if(ceilZ(sector)-z<pm.height+2)continue;
        z+=groundReliefAt(p.x,p.y,p.sector); // [personal] sits in the ground's hollows
        float dz=z+pm.height*0.5f-camera.eye[2],r=pm.radius+2;
        float ahead=dx*camera.forward[0]+dy*camera.forward[1]+dz*camera.forward[2];
        if(ahead<-r)continue;
        if(std::abs(dx*camera.right[0]+dy*camera.right[1]+dz*camera.right[2])>ahead*tanH+r*1.5f)continue;
        if(std::abs(dx*camera.up[0]+dy*camera.up[1]+dz*camera.up[2])>ahead*tanV+r*1.5f)continue;
        ensureImage(pm);
        // Light as a voxel thing gets it (addThing): sector light with seams,
        // flow and sun; baked light, its direction and lamp tint at mid height;
        // dynamic lights and the classic beam added into the baked tint.
        float light=lighting(sector);
        light=sunLightAt(p.x,p.y,sector,flowLightAt(p.x,p.y,sector,seamLightAt(p.x,p.y,sector,light)));
        StaticSample statics;
        std::array<float,3> baked=bakedLightAt(p.x,p.y,z+pm.height*0.5f,sector,&statics),beam{};
        for(unsigned n=0;n<flashes.count;++n) {
            if(fogOnly[n])continue;
            const Flash &f=flashes.lights[n];
            float contribution=flashAt(p.x,p.y,z+pm.height*0.5f,f);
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
        unsigned mode=MODE_SPRITE|MODE_VOXEL;
        if(debug){light=1;baked={0,0,0};tint=0xFFFFFFFFu;}
        else {mode|=MODE_RELIT;if(settings.detail)mode|=MODE_GROUNDED;}
        if(!pm.glow.empty())mode|=MODE_GLOWING_EYES;
        const auto &m=pm.model;
        float cs=std::cos(p.yaw),sn=std::sin(p.yaw);
        float ex=camera.eye[0]-p.x,ey=camera.eye[1]-p.y;
        VoxelInstance v={pm.key,pm.key,{p.x,p.y,z,0},{m.pivot[0],m.pivot[1],m.pivot[2],light},{cs,sn,0,0},
            {baked[0],baked[1],baked[2],0},{cs*ex+sn*ey+m.pivot[0],sn*ex-cs*ey+m.pivot[1],m.pivot[2]-(camera.eye[2]-z),0},{mode,packedStatics,tint,0}};
        voxelDraws.push_back(v);
    }
}
void detailPropsShutdown() {props.clear();builtLevel=~0u;builtKey=-1;}
} // namespace doom3d
