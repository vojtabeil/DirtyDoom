/* [personal] Detail cards: small textured, alpha-cut, purely visual quads
   placed deterministically from the map (seed: FNV-1a over the map lumps,
   decorations and pickups read from the THINGS lump, integer hashing only),
   with artwork generated per WAD from its own palette at Doom texel scale.
   - Cobwebs (sprite-lit): in concave ceiling corners, and sheets along the
     wall/ceiling joint of narrow passages. More in old stone and corrupted
     rooms, few in clean tech, none under the sky, never at doors or switches.
   - Cables (sprite-lit ribbons facing the eye): sagging between two ceiling
     anchors along computer walls and tech panels, across narrow tech
     corridors, or a loose end dangling; dark, sometimes coloured.
   - Chains (sprite-lit, turning about their axis): short, from hell and
     corrupted ceilings, sometimes ending in a hook.
   - Floor debris (flat, clipped to the sector, lit like the floor): paper,
     litter and dust in tech rooms, bone fragments and ash in hell, pebbles
     and dust in old stone, along walls and in corners.
   - Posters (on tech walls, blocky abstract notices, no text) and yellow and
     black warning stripes on floors at the edge of nukage and other hazards.
   Only rooms that never move get cards (no doors, lifts, crushers or any
   sector a line special can change); 64 units stay clear around pickups,
   128 around keys, and cards keep away from doors, switches and other
   special walls. In solid-map mode a card disappears once a crater reaches
   it. Settings: detailCards, detailCardsAmount; autoDetailDebug paints them
   in loud colours (webs magenta, cables cyan, chains yellow, debris green,
   posters orange, stripes red).
   [personal] Research clutter (detail_cards_research.inc; settings
   researchClutter, researchClutterAmount, independent of detailCards):
   broken glass, sheets of print, torn scraps, document fans, clipboards,
   folders, blood-stained and burnt papers in labs and offices, by
   computers, desks, doors and corpses, trails down corridors, glass under
   windows; debug: glass blue, papers white, bloody/burnt pink. */
#include "internal.h"
#include "../../../solid-volume/scene.h"
#include "../../../solid-volume/map_world.h"
extern const lab::Scene *SV_Scene();
extern const lab::MapWorld *SV_MapWorld();
extern "C" int SV_Edited(float x,float y,float z);

namespace doom3d {
namespace {
// ---------------------------------------------------------------------------
// What the textures are (data/texture-classes.json for DOOM's own; name
// prefixes for the rest): t tech, x crate, c computer, h hell, o old stone/wood,
// s switch, d door/key/exit, l lift/step, z hazard sign, q liquid, k sky.
const char *wallTable=
    "ASHWALL:o BIGDOOR1:d BIGDOOR2:d BIGDOOR3:d BIGDOOR4:d BIGDOOR5:d BIGDOOR6:d BIGDOOR7:d BLODGR1:h BLODGR2:h BLODGR3:h BLODGR4:h BLODRIP1:h BLODRIP2:h "
    "BLODRIP3:h BLODRIP4:h BRNBIGC:t BRNBIGL:t BRNBIGR:t BRNPOIS:z BRNPOIS2:z BRNSMAL1:t BRNSMAL2:t BRNSMALC:t BRNSMALL:t BRNSMALR:t BROVINE:t BROVINE2:t "
    "BROWN1:t BROWN144:t BROWN96:t BROWNGRN:t BROWNHUG:t BROWNPIP:t BROWNWEL:t CEMENT1:o CEMENT2:o CEMENT3:o CEMENT4:o CEMENT5:o CEMENT6:o CEMPOIS:z "
    "COMP2:c COMPBLUE:c COMPOHSO:c COMPSPAN:c COMPSTA1:c COMPSTA2:c COMPTALL:c COMPTILE:c COMPUTE1:c COMPUTE2:c COMPUTE3:c COMPWERD:c CRATE1:x CRATE2:x "
    "CRATELIT:x CRATINY:x CRATWIDE:x DOOR1:d DOOR3:d DOORBLU:d DOORBLU2:d DOORHI:d DOORRED:d DOORRED2:d DOORSTOP:d DOORTRAK:d DOORYEL:d DOORYEL2:d "
    "EXITDOOR:d EXITSIGN:d EXITSTON:d FIREBLU1:h FIREBLU2:h FIRELAV2:h FIRELAV3:h FIRELAVA:h FIREMAG1:h FIREMAG2:h FIREMAG3:h FIREWALA:h FIREWALB:h "
    "FIREWALL:h GRAY1:t GRAY2:t GRAY4:t GRAY5:t GRAY7:t GRAYBIG:t GRAYDANG:t GRAYPOIS:z GRAYTALL:t GRAYVINE:o GSTFONT1:h GSTFONT2:h GSTFONT3:h GSTGARG:h "
    "GSTLION:h GSTONE1:h GSTONE2:h GSTSATYR:h GSTVINE1:h GSTVINE2:h ICKDOOR1:d ICKWALL1:t ICKWALL2:t ICKWALL3:t ICKWALL4:t ICKWALL5:t ICKWALL6:t ICKWALL7:t "
    "MARBFAC2:h MARBFAC3:h MARBFACE:h MARBLE1:h MARBLE2:h MARBLE3:h MARBLOD1:h METAL:t METAL1:t MIDBRN1:t MIDGRATE:t MIDVINE1:o MIDVINE2:o NUKEPOIS:z "
    "NUKESLAD:t PIPE1:t PIPE2:t PIPE4:t PIPE6:t PLANET1:c PLAT1:l REDWALL:h REDWALL1:h ROCKRED1:h ROCKRED2:h ROCKRED3:h SHAWN1:t SHAWN2:t SHAWN3:t SKIN2:h "
    "SKINBORD:h SKINCUT:h SKINEDGE:h SKINFACE:h SKINLOW:h SKINMET1:h SKINMET2:h SKINSCAB:h SKINSYMB:h SKINTEK1:h SKINTEK2:h SKSNAKE1:h SKSNAKE2:h "
    "SKSPINE1:h SKSPINE2:h SKULWAL3:h SKULWALL:h SKY1:k SKY2:k SKY3:k SKY4:k SLADPOIS:z SLADRIP1:t SLADRIP2:t SLADRIP3:t SLADSKUL:t SLADWALL:t SP_DUDE1:h "
    "SP_DUDE2:h SP_DUDE3:h SP_DUDE4:h SP_DUDE5:h SP_DUDE6:h SP_FACE1:h SP_HOT1:h SP_ROCK1:o SP_ROCK2:o STARBR2:t STARG1:t STARG2:t STARG3:t STARGR1:t "
    "STARGR2:t STARTAN1:t STARTAN2:t STARTAN3:t STEP1:l STEP2:l STEP3:l STEP4:l STEP5:l STEP6:l STEPLAD1:l STEPTOP:l STONE:o STONE2:o STONE3:o STONGARG:o "
    "STONPOIS:z SW1BLUE:s SW1BRCOM:s SW1BRN1:s SW1BRN2:s SW1BRNGN:s SW1BROWN:s SW1CMT:s SW1COMM:s SW1COMP:s SW1DIRT:s SW1EXIT:s SW1GARG:s SW1GRAY:s "
    "SW1GRAY1:s SW1GSTON:s SW1HOT:s SW1LION:s SW1METAL:s SW1PIPE:s SW1SATYR:s SW1SKIN:s SW1SLAD:s SW1STARG:s SW1STON1:s SW1STON2:s SW1STONE:s SW1STRTN:s "
    "SW1VINE:s SW1WOOD:s SW2BLUE:s SW2BRCOM:s SW2BRN1:s SW2BRN2:s SW2BRNGN:s SW2BROWN:s SW2CMT:s SW2COMM:s SW2COMP:s SW2DIRT:s SW2EXIT:s SW2GARG:s "
    "SW2GRAY:s SW2GRAY1:s SW2GSTON:s SW2HOT:s SW2LION:s SW2METAL:s SW2PIPE:s SW2SATYR:s SW2SKIN:s SW2SLAD:s SW2STARG:s SW2STON1:s SW2STON2:s SW2STONE:s "
    "SW2STRTN:s SW2VINE:s SW2WOOD:s TEKWALL1:t TEKWALL2:t TEKWALL3:t TEKWALL4:t TEKWALL5:t WOOD1:o WOOD3:o WOOD4:o WOOD5:o WOODGARG:o WOODSKUL:o ";
const char *flatTable=
    "BLOOD1:q BLOOD2:q BLOOD3:q CEIL1_1:o CEIL3_1:t CEIL3_2:t CEIL3_3:t CEIL3_5:t CEIL3_6:t CEIL4_1:t CEIL4_2:t CEIL4_3:t CEIL5_1:t CEIL5_2:t COMP01:t "
    "CONS1_1:c CONS1_5:c CONS1_7:c CRATOP1:x CRATOP2:x DEM1_1:h DEM1_2:h DEM1_3:h DEM1_4:h DEM1_5:h DEM1_6:h FLAT1:o FLAT10:o FLAT18:t FLAT19:t FLAT1_1:o "
    "FLAT1_2:o FLAT1_3:o FLAT20:t FLAT23:t FLAT3:t FLAT4:t FLAT5:t FLAT5_1:o FLAT5_2:o FLAT5_4:o FLAT5_5:o FLAT5_6:h FLAT5_7:o FLAT5_8:o FLAT8:o FLAT9:t "
    "FLOOR0_1:t FLOOR0_2:t FLOOR0_3:t FLOOR0_5:t FLOOR0_6:t FLOOR0_7:t FLOOR1_1:t FLOOR1_6:h FLOOR3_3:o FLOOR4_1:t FLOOR4_5:t FLOOR4_6:t FLOOR4_8:t "
    "FLOOR5_1:t FLOOR5_2:t FLOOR5_3:t FLOOR5_4:t FLOOR6_1:h FLOOR6_2:o FLOOR7_1:o FLOOR7_2:o FWATER1:q FWATER2:q FWATER3:q FWATER4:q F_SKY1:k LAVA1:q "
    "LAVA2:q LAVA3:q LAVA4:q MFLR8_1:o MFLR8_2:o MFLR8_3:o MFLR8_4:o NUKAGE1:q NUKAGE2:q NUKAGE3:q SFLR6_1:h SFLR6_4:h SFLR7_1:h SFLR7_4:h STEP1:l STEP2:l ";
struct Prefix { const char *prefix;char cls; };
const Prefix wallPrefixes[]={
    {"SW1",'s'},{"SW2",'s'},{"BIGDOOR",'d'},{"SPCDOOR",'d'},{"DOOR",'d'},{"EXIT",'d'},{"PLAT",'l'},{"STEP",'l'},
    {"COMP",'c'},{"SPACEW",'c'},{"TEK",'t'},{"SILVER",'t'},{"METAL",'t'},{"BRONZE",'t'},{"MODWALL",'t'},{"PANEL",'t'},
    {"PIPE",'t'},{"CRAT",'x'},{"GRAY",'t'},{"STAR",'t'},{"SHAWN",'t'},{"BRN",'t'},{"BROWN",'t'},{"LITE",'t'},{"SUPPORT",'t'},
    {"BRICK",'o'},{"BSTONE",'o'},{"STONE",'o'},{"CEMENT",'o'},{"ROCK",'o'},{"STUCCO",'o'},{"WOOD",'o'},{"ZIMMER",'o'},
    {"TANROCK",'o'},{"MOSS",'o'},{"SK",'h'},{"MARB",'h'},{"FIRE",'h'},{"GST",'h'},{"BLOD",'h'},{"SP_",'h'},{"SKY",'k'}};
const Prefix flatPrefixes[]={
    {"F_SKY",'k'},{"NUKAGE",'q'},{"FWATER",'q'},{"LAVA",'q'},{"BLOOD",'q'},{"SLIME",'q'},{"CEIL",'t'},{"FLOOR0",'t'},
    {"FLOOR4",'t'},{"FLOOR5",'t'},{"GRASS",'o'},{"RROCK",'o'},{"MFLR",'o'},{"SFLR",'h'},{"DEM",'h'}};
std::unordered_map<std::string,char> parseTable(const char *table) {
    std::unordered_map<std::string,char> out;
    std::string word;
    for(const char *p=table;;++p) {
        if(*p==' '||!*p) {
            size_t colon=word.find(':');
            if(colon!=std::string::npos&&colon+1<word.size())out[word.substr(0,colon)]=word[colon+1];
            word.clear();
            if(!*p)break;
        } else word+=*p;
    }
    return out;
}
char classify(const char *name,bool flat) {
    static const auto walls=parseTable(wallTable),flats=parseTable(flatTable);
    if(!name[0]||name[0]=='-')return 0;
    const auto &table=flat?flats:walls;
    auto found=table.find(name);
    if(found!=table.end())return found->second;
    if(!flat&&strstr(name,"POIS"))return 'z';
    const Prefix *first=flat?std::begin(flatPrefixes):std::begin(wallPrefixes),*last=flat?std::end(flatPrefixes):std::end(wallPrefixes);
    for(const Prefix *p=first;p!=last;++p)if(strncmp(name,p->prefix,strlen(p->prefix))==0)return p->cls;
    return 0;
}
char textureClass(int texture) {
    if(texture<=0||texture>=numtextures)return 0;
    char name[9]={};R_TextureName(texture,name);
    return classify(name,false);
}
char flatClass(int pic) {
    if(pic<0||pic>=numflats)return 0;
    char name[9]={};memcpy(name,lumpinfo[firstflat+pic].name,8);
    return classify(name,true);
}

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
    if(lump<0)return hash32((uint32_t)gameepisode*7919u+(uint32_t)gamemap*104729u+0x6d2b79f5u);
    uint32_t h=2166136261u;
    for(int part:{ML_THINGS,ML_LINEDEFS,ML_SIDEDEFS,ML_VERTEXES,ML_SECTORS}) {
        int length=W_LumpLength(lump+part);
        if(length>0)h=fnv(h,(const unsigned char*)W_CacheLumpNum(lump+part,PU_CACHE),(size_t)length);
    }
    return h;
}
// A deterministic number in [0,1) from the seed and up to three integers.
float unit(uint32_t seed,uint32_t a,uint32_t b=0,uint32_t c=0) {
    return (hash32(seed^hash32(a*2654435761u^hash32(b*0x9e3779b9u^c*0x85ebca6bu)))&0xffffff)/16777216.0f;
}
struct Clear { float x,y,radius; };
std::vector<Clear> keepClear(int lump) {
    std::vector<Clear> out;
    if(lump<0)return out;
    int length=W_LumpLength(lump+ML_THINGS);
    const unsigned char *data=(const unsigned char*)W_CacheLumpNum(lump+ML_THINGS,PU_CACHE);
    for(int i=0;i+10<=length;i+=10) {
        auto s=[&](int o){return (int)(short)(data[i+o]|data[i+o+1]<<8);};
        int type=s(6);float radius=0;
        if(type==5||type==6||type==13||type==38||type==39||type==40)radius=128;           // keys
        else if((type>=2001&&type<=2049)||type==8||type==17||type==83)radius=64;          // pickups
        else if((type>=1&&type<=4)||type==11||type==14)radius=40;                        // starts, teleport exits
        if(radius>0)out.push_back({(float)s(0),(float)s(2),radius});
    }
    return out;
}

// ---------------------------------------------------------------------------
// Artwork: generated per WAD from its palette, cached in images under keys
// clear of walls, lumps, blood and ragdoll cards.
constexpr int detailKeyBase=-0x48000000;
enum { V_WEB=0,V_WEBS=4,V_EDGE=4,V_EDGES=2,V_CABLE=6,V_CABLES=6,V_CHAIN=12,V_HOOK=13,V_PAPER=14,V_PAPERS=3,V_LITTER=17,V_LITTERS=2,
       V_DUST=19,V_BONE=20,V_BONES=3,V_ASH=23,V_ASHES=2,V_PEBBLE=25,V_POSTER=26,V_POSTERS=4,V_STRIPE=30,
       // [personal] Research clutter (detail_cards_research.inc).
       V_GLASS=31,V_GLASSES=4,V_BLOWN=35,V_BLOWNS=2,V_SHEET=37,V_SHEETS=4,V_SCRAP=41,V_SCRAPS=2,V_FAN=43,V_FANS=2,V_CLIP=45,V_FOLDER=46,
       V_BLOODY=47,V_BLOODIES=2,V_BURNT=49,V_BURNTS=2,V_COUNT=51 };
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
struct Canvas {
    int w,h;std::vector<byte> px;
    Canvas(int width,int height):w(width),h(height),px((size_t)width*height*2,0) {}
    void put(int x,int y,byte index) {if(x<0||y<0||x>=w||y>=h)return;size_t i=((size_t)y*w+x)*2;px[i]=index;px[i+1]=255;}
    void erase(int x,int y) {if(x<0||y<0||x>=w||y>=h)return;px[((size_t)y*w+x)*2+1]=0;}
    bool has(int x,int y) const {return x>=0&&y>=0&&x<w&&y<h&&px[((size_t)y*w+x)*2+1];}
};
// A thread from (x0,y0) to (x1,y1) sagging by sag texels toward (sx,sy),
// each texel kept with the given chance.
template<class Put> void thread(float x0,float y0,float x1,float y1,float sagX,float sagY,uint32_t seed,float keep,Put put) {
    int steps=std::max(2,(int)std::ceil(std::hypot(x1-x0,y1-y0)*1.5f));
    int lastX=INT_MIN,lastY=INT_MIN;
    for(int i=0;i<=steps;++i) {
        float t=i/(float)steps,bow=4*t*(1-t);
        int x=(int)std::floor(x0+(x1-x0)*t+sagX*bow),y=(int)std::floor(y0+(y1-y0)*t+sagY*bow);
        if(x==lastX&&y==lastY)continue;
        lastX=x;lastY=y;
        if(hashUnit(x,y,seed)<keep)put(x,y);
    }
}
std::array<int,3> mixColor(std::array<int,3> a,std::array<int,3> b,float t) {
    return {int(a[0]+(b[0]-a[0])*t),int(a[1]+(b[1]-a[1])*t),int(a[2]+(b[2]-a[2])*t)};
}
byte idx(std::array<int,3> c) {return paletteIndex(c[0],c[1],c[2]);}
byte dusty(float shade) {int l=(int)(120+100*std::clamp(shade,0.0f,1.0f));return paletteIndex(l,l*97/100,l*90/100);}

Canvas makeWeb(int v,uint32_t seed) {
    Canvas c(48,32);
    float cx=24,cy=0.5f;
    auto inside=[&](float x,float y){return std::abs(x-24)/24+y/31.5f<=1.0f&&y>=0;};
    auto put=[&](int x,int y,float shade){if(inside(x+0.5f,y+0.5f))c.put(x,y,dusty(shade));};
    int rays=5+int(hash32(seed)%4);
    std::vector<float> angles;
    for(int i=0;i<rays;++i)angles.push_back((0.10f+0.80f*(i+0.25f+0.5f*hashUnit(i,1,seed))/rays)*doomPi);
    for(int i=0;i<rays;++i) {
        float a=angles[i],reach=40;
        thread(cx,cy,cx+std::cos(a)*reach,cy+std::sin(a)*reach*0.85f,0,0,seed^(uint32_t)i*77u,0.88f,[&](int x,int y){put(x,y,0.55f+0.3f*hashUnit(x,y,seed^5u));});
    }
    // The spiral: straight runs between neighbouring spokes, sagging inward.
    float radius=3.5f+2*hashUnit(0,2,seed);
    for(int ring=0;radius<34;++ring) {
        for(int i=0;i+1<rays;++i) {
            float r0=radius*(0.92f+0.16f*hashUnit(ring,i,seed^9u)),r1=radius*(0.92f+0.16f*hashUnit(ring,i+1,seed^9u));
            float x0=cx+std::cos(angles[i])*r0,y0=cy+std::sin(angles[i])*r0*0.85f,x1=cx+std::cos(angles[i+1])*r1,y1=cy+std::sin(angles[i+1])*r1*0.85f;
            float mx=(x0+x1)*0.5f-cx,my=(y0+y1)*0.5f-cy,ml=std::max(0.01f,std::hypot(mx,my));
            thread(x0,y0,x1,y1,-mx/ml*0.9f,-my/ml*0.9f,seed^(uint32_t)(ring*31+i),0.72f-ring*0.04f,[&](int x,int y){put(x,y,0.45f+0.4f*hashUnit(x,y,seed^7u));});
        }
        radius+=3.5f+2.5f*hashUnit(ring,3,seed)+ring*0.6f;
    }
    // Anchor threads along both walls, broken.
    thread(0.5f,0.5f,24,31,0,0,seed^11u,0.45f,[&](int x,int y){put(x,y,0.5f);});
    thread(47.5f,0.5f,24,31,0,0,seed^13u,0.45f,[&](int x,int y){put(x,y,0.5f);});
    // A dust clump or two caught in it.
    for(int n=0;n<1+(v&1);++n) {
        float px=cx+(hashUnit(n,4,seed)-0.5f)*14,py=3+hashUnit(n,5,seed)*8;
        for(int y=(int)py-2;y<=(int)py+2;++y)for(int x=(int)px-2;x<=(int)px+2;++x)
            if(std::hypot(x+0.5f-px,y+0.5f-py)<1.9f&&((x+y)&1))put(x,y,0.3f);
    }
    return c;
}
Canvas makeEdgeWeb(int v,uint32_t seed) {
    // Seen from the room: a few small fans hung from the ceiling line (top)
    // down to the wall (bottom), joined by sagging cross threads.
    Canvas c(64,16);
    auto put=[&](int x,int y,float shade) {
        float end=std::min(x+0.5f,63.5f-x)/8.0f; // Thin out toward the ends.
        if(end<1&&hashUnit(x,y,seed^21u)>end)return;
        c.put(x,y,dusty(shade));
    };
    int fans=1+v;
    for(int f=0;f<fans;++f) {
        float ax=10+44*(f+0.2f+0.6f*hashUnit(f,1,seed))/fans;
        int spokes=5+int(hashUnit(f,2,seed)*3);
        float width=26+16*hashUnit(f,3,seed),lean=(hashUnit(f,8,seed)-0.5f)*14;
        for(int k=0;k<spokes;++k) {
            if(hashUnit(f,20+k,seed)<0.2f)continue; // a broken spoke
            float spread=(k/(float)(spokes-1)-0.5f)*width+lean+(hashUnit(f,30+k,seed)-0.5f)*5;
            float reach=9+6.5f*hashUnit(f,40+k,seed),startX=ax+(hashUnit(f,50+k,seed)-0.5f)*4;
            thread(startX,0,ax+spread*reach/15.5f,reach,(hashUnit(f,60+k,seed)-0.5f)*3,0,seed^(uint32_t)(f*16+k),0.82f,
                   [&](int x,int y){put(x,y,0.5f+0.3f*hashUnit(x,y,seed));});
        }
        for(int r=0;r<2;++r) {
            float y=5+5*r+2*hashUnit(f,4+r,seed),w=(6+5*r)*(0.9f+0.3f*hashUnit(f,6+r,seed));
            thread(ax-w,y,ax+w,y,0,1.5f,seed^(uint32_t)(f*8+r+99),0.8f,[&](int x,int y2){put(x,y2,0.45f+0.3f*hashUnit(x,y2,seed^3u));});
        }
    }
    return c;
}
Canvas makeCable(int v) {
    Canvas c(2,32);
    static const std::array<int,3> dark[6]={{22,22,24},{40,38,36},{100,22,18},{140,110,24},{30,38,104},{30,78,32}};
    std::array<int,3> base=dark[v],light=mixColor(base,{255,255,255},v<2?0.12f:0.25f);
    for(int y=0;y<32;++y) {
        bool band=v<2?(y%16==5||y%16==6):(y%8==3);
        std::array<int,3> b=band?(v<2?std::array<int,3>{86,82,72}:mixColor(base,{0,0,0},0.45f)):base;
        std::array<int,3> l=band?mixColor(b,{255,255,255},0.1f):light;
        c.put(0,y,idx(b));c.put(1,y,idx(l));
    }
    return c;
}
Canvas makeChain() {
    Canvas c(6,14);
    std::array<int,3> dark={34,30,28},mid={66,60,54},light={112,104,94},rust={92,54,32};
    // A link seen face on (rows 0-7), the next edge on (rows 6-13).
    for(int y=0;y<8;++y)for(int x=0;x<6;++x) {
        float dx=(x+0.5f-3)/3.0f,dy=(y+0.5f-4)/4.0f,d=std::sqrt(dx*dx+dy*dy);
        if(d<0.5f||d>1.05f)continue;
        auto color=x<2?dark:x>3?light:mid;
        if(hashUnit(x,y,77u)<0.18f)color=rust;
        c.put(x,y,idx(color));
    }
    for(int y=6;y<14;++y){c.put(2,y,idx(y==6||y==13?dark:mid));c.put(3,y,idx(y==6||y==13?mid:light));}
    return c;
}
Canvas makeHook() {
    Canvas c(8,12);
    std::array<int,3> dark={34,30,28},mid={70,64,58},light={118,110,100};
    for(int y=0;y<9;++y){c.put(1,y,idx(dark));c.put(2,y,idx(mid));}
    for(int y=0;y<12;++y)for(int x=0;x<8;++x) {
        float dx=x+0.5f-4.5f,dy=y+0.5f-8.5f,d=std::hypot(dx,dy);
        if(dy>=0&&d>1.6f&&d<3.4f)c.put(x,y,idx(dx<0?mid:light));
    }
    for(int y=5;y<9;++y)c.put(7,y,idx(light));
    c.put(6,5,idx(light));
    return c;
}
Canvas makePaper(int v,uint32_t seed) {
    Canvas c(12,12);
    static const std::array<int,3> tones[3]={{214,212,204},{214,202,150},{176,186,196}};
    std::array<int,3> tone=tones[v%3];
    Point corners[4]={{1+2*hashUnit(0,0,seed),1+2*hashUnit(0,1,seed)},{11-2*hashUnit(1,0,seed),1+3*hashUnit(1,1,seed)},
                      {11-2*hashUnit(2,0,seed),11-2*hashUnit(2,1,seed)},{1+3*hashUnit(3,0,seed),11-2*hashUnit(3,1,seed)}};
    auto inside=[&](float x,float y) {
        for(int i=0;i<4;++i){Point a=corners[i],b=corners[(i+1)%4];if((b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x)<0)return false;}
        return true;
    };
    float crease=hashUnit(5,5,seed);
    for(int y=0;y<12;++y)for(int x=0;x<12;++x) {
        if(!inside(x+0.5f,y+0.5f))continue;
        float shade=0.9f+0.1f*hashUnit(x,y,seed^3u);
        if(std::abs((x-y)*(crease-0.5f)*2+(x+y-11)*0.3f)<0.6f)shade-=0.18f; // A fold.
        auto color=mixColor({0,0,0},tone,shade);
        // Blocky print rows: not text, just the rhythm of a printout.
        if(y%3==1&&y>2&&y<10&&x>2&&x<10&&hashUnit(x/2,y,seed^5u)<0.7f)color=mixColor(tone,{40,40,44},0.55f);
        c.put(x,y,idx(color));
    }
    // A torn edge: nibble a few border texels.
    for(int y=0;y<12;++y)for(int x=0;x<12;++x)
        if(c.has(x,y)&&(!c.has(x-1,y)||!c.has(x+1,y)||!c.has(x,y-1)||!c.has(x,y+1))&&hashUnit(x,y,seed^9u)<0.3f)c.erase(x,y);
    return c;
}
Canvas makeLitter(int v,uint32_t seed) {
    Canvas c(16,16);
    static const std::array<int,3> colors[6]={{58,48,38},{88,88,86},{116,68,40},{40,40,40},{150,150,140},{150,118,56}};
    int bits=5+int(hash32(seed)%4)+v;
    for(int n=0;n<bits;++n) {
        int x=2+int(hashUnit(n,1,seed)*12),y=2+int(hashUnit(n,2,seed)*12),w=1+int(hashUnit(n,3,seed)*2),h=1+int(hashUnit(n,4,seed)*2);
        auto color=colors[int(hashUnit(n,5,seed)*6)%6];
        for(int dy=0;dy<h;++dy)for(int dx=0;dx<w;++dx)c.put(x+dx,y+dy,idx(mixColor({0,0,0},color,dy==h-1&&h>1?0.75f:1.0f)));
    }
    return c;
}
Canvas makeDust(uint32_t seed) {
    Canvas c(16,16);
    for(int y=0;y<16;++y)for(int x=0;x<16;++x) {
        float d=std::hypot(x+0.5f-8,y+0.5f-8)/8;
        if(hashUnit(x,y,seed)<0.42f*(1-d)) {int l=70+int(40*hashUnit(x,y,seed^1u));c.put(x,y,paletteIndex(l,l*92/100,l*80/100));}
    }
    return c;
}
Canvas makeBone(int v,uint32_t seed) {
    Canvas c(16,8);
    std::array<int,3> light={206,194,162},mid={154,138,108},shadow={98,86,66};
    auto put=[&](int x,int y,float shade){c.put(x,y,idx(shade>0.66f?light:shade>0.33f?mid:shadow));};
    if(v==0||v==1) {
        int end=v==0?13:9;
        for(int x=3;x<=end;++x){put(x,3,0.8f);put(x,4,0.45f);}
        for(int y=2;y<=5;++y){put(1,y,y<4?0.8f:0.3f);put(2,y,y<4?0.9f:0.4f);}
        if(v==0)for(int y=2;y<=5;++y){put(14,y,y<4?0.8f:0.3f);put(13,y,y<4?0.9f:0.4f);}
        else {put(end+1,3,0.6f);put(end+1,2,0.5f);put(end+2,4,0.4f);} // Splintered.
    } else {
        // A rib's curve and a chip.
        for(int x=2;x<14;++x){float t=(x-2)/11.0f;int y=(int)std::lround(5-4*t*(1-t)*3.2f);put(x,y,0.85f);put(x,y+1,0.35f);}
        put(11,6,0.6f);put(12,6,0.4f);
    }
    (void)seed;
    return c;
}
Canvas makeAsh(int v,uint32_t seed) {
    Canvas c(16,16);
    static const std::array<int,3> colors[4]={{30,28,26},{50,46,42},{72,66,60},{86,32,22}};
    int flakes=10+v*4;
    for(int n=0;n<flakes;++n) {
        int x=1+int(hashUnit(n,1,seed)*14),y=1+int(hashUnit(n,2,seed)*14);
        float pick=hashUnit(n,3,seed);
        auto color=colors[pick<0.06f?3:int(pick*3)%3];
        c.put(x,y,idx(color));
        if(hashUnit(n,4,seed)<0.5f)c.put(x+1,y,idx(color));
        if(hashUnit(n,5,seed)<0.3f)c.put(x,y+1,idx(colors[0]));
    }
    return c;
}
Canvas makePebbles(uint32_t seed) {
    Canvas c(16,16);
    int stones=4+int(hash32(seed)%3);
    for(int n=0;n<stones;++n) {
        int x=2+int(hashUnit(n,1,seed)*11),y=2+int(hashUnit(n,2,seed)*11),w=2+int(hashUnit(n,3,seed)*2);
        int l=78+int(hashUnit(n,4,seed)*40);
        for(int dy=0;dy<2;++dy)for(int dx=0;dx<w;++dx) {
            int s=dy==0&&dx==0?l+24:dy==1?l-20:l;
            c.put(x+dx,y+dy,paletteIndex(s,s*94/100,s*84/100));
        }
    }
    return c;
}
Canvas makePoster(int v,uint32_t seed) {
    Canvas c(24,32);
    static const std::array<int,3> grounds[4]={{196,196,186},{208,198,146},{168,178,188},{188,168,146}};
    static const std::array<int,3> accents[4]={{168,40,30},{40,60,150},{40,110,50},{200,118,30}};
    std::array<int,3> ground=grounds[v],accent=accents[(v+int(hash32(seed)%3))%4],ink={40,40,44},edge=mixColor(ground,{0,0,0},0.4f);
    for(int y=0;y<32;++y)for(int x=0;x<24;++x) {
        auto color=ground;
        if(x==0||y==0||x==23||y==31)color=edge;
        else if(y>=2&&y<=5&&x>=2&&x<=21)color=accent;                      // header bar
        else if(y==29&&x>=2&&x<=21)color=accent;                            // footer rule
        c.put(x,y,idx(color));
    }
    // A pictogram from blocks: a warning triangle or a ring. [personal] No arrows: they could read as route hints.
    int kind=int(hash32(seed^0x55u)%2);
    for(int y=8;y<20;++y)for(int x=5;x<19;++x) {
        float dx=x+0.5f-12,dy=y+0.5f-14;bool on=false,fill=false;
        if(kind==0){float half=(y-8)*0.58f;on=std::abs(dx)<=half+0.5f&&std::abs(dx)>=half-1.0f;on=on||y==19;fill=std::abs(dx)<half-1.0f&&y<19;}
        else if(kind==1){float d=std::hypot(dx,dy);on=d<5.8f&&d>4.2f;fill=d<=4.2f&&std::abs(dx)<1;}
        else {on=(std::abs(dy)<1.2f&&dx>-5&&dx<2)||(dx>=1&&std::abs(dy)<=5-(dx-1)*1.2f&&dx<6);}
        if(on)c.put(x,y,idx(ink));
        else if(fill)c.put(x,y,idx(kind==0?accent:ink));
    }
    // Rows of blocks where a notice's lines would be.
    for(int y=22;y<=27;y+=2) {
        int x=3,end=21-int(hashUnit(y,1,seed)*6);
        while(x<end){int run=2+int(hashUnit(x,y,seed)*4);for(int k=0;k<run&&x+k<end;++k)c.put(x+k,y,idx(mixColor(ink,ground,0.35f)));x+=run+1;}
    }
    // Grime, and a torn corner.
    for(int y=1;y<31;++y)for(int x=1;x<23;++x)if(hashUnit(x,y,seed^0x77u)<0.05f)c.put(x,y,idx(mixColor(ground,{0,0,0},0.3f)));
    int corner=int(hash32(seed^0x99u)%4);
    for(int y=0;y<5;++y)for(int x=0;x<5;++x)if(x+y<4)c.erase(corner&1?23-x:x,corner&2?31-y:y);
    return c;
}
Canvas makeStripe(uint32_t seed) {
    Canvas c(16,8);
    for(int y=0;y<8;++y)for(int x=0;x<16;++x) {
        bool yellow=((x+y)/4)%2==0;
        float wear=hashUnit(x,y,seed);
        if(wear<0.07f)continue;                                   // paint gone: the floor shows
        std::array<int,3> color=yellow?std::array<int,3>{196,164,32}:std::array<int,3>{32,30,28};
        if(wear<0.16f)color={92,86,70};                           // scuffed
        c.put(x,y,idx(color));
    }
    return c;
}
#include "detail_cards_research.inc"
// Loud colour per card type for autoDetailDebug.
std::array<int,3> debugColor(int variant) {
    if(variant>=V_GLASS)return variant<V_SHEET?std::array<int,3>{60,130,255}:variant>=V_BLOODY?std::array<int,3>{255,120,120}:std::array<int,3>{255,255,255};
    if(variant<V_EDGE)return {255,0,255};
    if(variant<V_CABLE)return {255,96,255};
    if(variant<V_CHAIN)return {0,255,255};
    if(variant<=V_HOOK)return {255,255,0};
    if(variant<V_POSTER)return {0,255,0};
    if(variant<V_STRIPE)return {255,140,0};
    return {255,0,0};
}
Image &cardImage(int variant,bool debug) {
    int key=detailKeyBase+variant+(debug?256:0);
    auto found=images.find(key);if(found!=images.end())return found->second;
    uint32_t seed=hash32((uint32_t)variant*0x9e3779b9u+0x2545f491u);
    Canvas c=variant<V_EDGE?makeWeb(variant-V_WEB,seed):variant<V_CABLE?makeEdgeWeb(variant-V_EDGE,seed):variant<V_CHAIN?makeCable(variant-V_CABLE):
             variant==V_CHAIN?makeChain():variant==V_HOOK?makeHook():variant<V_LITTER?makePaper(variant-V_PAPER,seed):
             variant<V_DUST?makeLitter(variant-V_LITTER,seed):variant==V_DUST?makeDust(seed):variant<V_ASH?makeBone(variant-V_BONE,seed):
             variant<V_PEBBLE?makeAsh(variant-V_ASH,seed):variant==V_PEBBLE?makePebbles(seed):variant<V_STRIPE?makePoster(variant-V_POSTER,seed):
             variant==V_STRIPE?makeStripe(seed):makeResearchArt(variant,seed);
    if(debug) {
        auto loud=debugColor(variant);byte index=idx(loud);
        for(size_t i=0;i+1<c.px.size();i+=2)if(c.px[i+1])c.px[i]=index;
    }
    return images.emplace(key,upload(c.w,c.h,c.px.data())).first->second;
}

// ---------------------------------------------------------------------------
// The cards of this level.
enum Kind { K_WEB,K_EDGEWEB,K_CABLE,K_CHAIN,K_DEBRIS,K_POSTER,K_STRIPE,K_GLASS,K_PAPERS,K_STONE,K_KINDS }; // [personal] K_STONE: detail_cards_stone.inc
// [personal] Research clutter types, for the log.
enum { R_GLASS,R_BLOWN,R_SHEET,R_SCRAP,R_FAN,R_CLIP,R_FOLDER,R_BLOODY,R_BURNT,R_TYPES };
const char *researchNames[R_TYPES]={"glass","blown glass","sheets","scraps","fans","clipboards","folders","bloody papers","burnt papers"};
const int researchBase[R_TYPES]={V_GLASS,V_BLOWN,V_SHEET,V_SCRAP,V_FAN,V_CLIP,V_FOLDER,V_BLOODY,V_BURNT};
const int researchVariants[R_TYPES]={V_GLASSES,V_BLOWNS,V_SHEETS,V_SCRAPS,V_FANS,1,1,V_BLOODIES,V_BURNTS};
struct Card {
    int kind=0,sector=0,variant=0,rtype=-1;
    bool sprite=false,hook=false,hidden=false;
    float x=0,y=0,z=0,reach=0;            // centre and radius for culling and lighting
    size_t first=0,count=0;               // static triangles (vertices), or strand points
    float width=0,texScale=1;             // strands: ribbon width, texels per unit along
    float nx=0,ny=0,nz=0;                 // decals: the surface normal to lift along
    int line=-1,side=0;                   // posters: their wall
    float hx=0,hy=0;                      // -detailcardslog: which way the room lies
    std::array<float,3> baked{};unsigned tint=0xFFFFFFFFu;
    std::array<std::array<float,3>,3> checks{};int checkCount=0;
};
std::vector<Card> cards;
std::vector<Vertex> staticVertices;
std::vector<std::array<float,3>> strandPoints;
unsigned builtLevel=~0u;int builtKey=-1;unsigned bakedKey=~0u,hiddenRevision=~0u,builtPanes=~0u;
std::array<int,K_KINDS> kindCounts{};

struct Edge {
    int line,side,sector;Point a,b,d,n;float length;
    bool ceilWall,floorWall,protectedWall;float ceilHeight;
    char ceilClass,floorClass;bool computer;
    int va,vb;
};
float segmentDistance(Point p,Point a,Point b) {
    float ex=b.x-a.x,ey=b.y-a.y,l=ex*ex+ey*ey;
    float t=l>0?std::clamp(((p.x-a.x)*ex+(p.y-a.y)*ey)/l,0.0f,1.0f):0;
    return std::hypot(p.x-a.x-ex*t,p.y-a.y-ey*t);
}
int sectorOf(float x,float y) {return int(R_PointInSubsector((fixed_t)(x*FRACUNIT),(fixed_t)(y*FRACUNIT))->sector-sectors);}

float researchAmount() {return settings.researchClutter?std::clamp(settings.researchClutterAmount,0.0f,2.0f):0.0f;}
int settingsKey() {return (settings.detailCards?1+(int)std::lround(std::clamp(settings.detailCardsAmount,0.0f,1.5f)*100):0)+1000*(int)std::lround(researchAmount()*100)+
                         1000000*(settings.stoneDebris?1+(int)std::lround(std::clamp(settings.stoneDebrisAmount,0.0f,2.0f)*100):0);}

void addCheck(Card &card,float x,float y,float z) {if(card.checkCount<3)card.checks[card.checkCount++]={x,y,z};}

// A rotated rectangle on a sector's floor, clipped to its polygons (as
// flatBlood does): half sizes along and across angle, texels per unit.
void flatCard(Card &card,float cx,float cy,float halfU,float halfV,float angle,float texelsU,float texelsV,const Image &image,bool flip) {
    const sector_t &sector=sectors[card.sector];
    float c=std::cos(angle),s=std::sin(angle),reach=std::hypot(halfU,halfV);
    Point across={c,s},up={-s,c};
    auto corner=[&](float u,float v){return Point{cx+across.x*u+up.x*v,cy+across.y*u+up.y*v};};
    std::vector<Point> square={corner(-halfU,-halfV),corner(halfU,-halfV),corner(halfU,halfV),corner(-halfU,halfV)};
    float z=detailFloorZ(&sector,cx,cy);
    card.first=staticVertices.size();
    for(int leaf:sectorFloors[card.sector]) {
        const auto &b=floorBounds[leaf];
        if(b[2]<cx-reach||b[0]>cx+reach||b[3]<cy-reach||b[1]>cy+reach)continue;
        auto polygon=floors[leaf];
        for(size_t n=0;n<square.size()&&!polygon.empty();++n) {
            Point a=square[n],d=square[(n+1)%square.size()];
            polygon=clip(polygon,a,{d.x-a.x,d.y-a.y},false);
        }
        auto vertex=[&](Point p) {
            float u=((p.x-cx)*across.x+(p.y-cy)*across.y+halfU)*texelsU,v=(halfV-((p.x-cx)*up.x+(p.y-cy)*up.y))*texelsV;
            if(flip)u=image.width-u;
            Vertex out{};out.x=p.x;out.y=p.y;out.z=detailFloorZ(&sector,p.x,p.y);out.u=u;out.v=v;out.mode=sectorMode(&sector);
            return out;
        };
        for(size_t n=1;n+1<polygon.size();++n)
            for(Point p:{polygon[0],polygon[n],polygon[n+1]})staticVertices.push_back(vertex(p));
    }
    card.count=staticVertices.size()-card.first;
    card.x=cx;card.y=cy;card.z=z;card.reach=reach;card.nz=1;
    addCheck(card,cx,cy,z-1);addCheck(card,cx,cy,z+1);
}

#include "detail_cards_stone.inc"

void build() {
    cards.clear();staticVertices.clear();strandPoints.clear();kindCounts={};stoneCardCounts={};
    bakedKey=~0u;hiddenRevision=~0u;
    float scale=settings.detailCards?std::clamp(settings.detailCardsAmount,0.0f,1.5f)/0.5f:0.0f,rscale=researchAmount();
    float sscale=stoneCardAmount();
    if((scale<=0&&rscale<=0&&sscale<=0)||numsectors<=0)return;
    int lump=mapLump();
    uint32_t seed=mapHash(lump);
    std::vector<Clear> clear=keepClear(lump);
    auto clearOf=[&](float x,float y,float margin) {
        for(const Clear &c:clear)if(std::hypot(c.x-x,c.y-y)<c.radius+margin)return false;
        return true;
    };
    // Sectors that may move: tagged by a line special, timed doors, and the
    // door sectors behind manual door lines.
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
    // Room themes: usage-weighted votes of each sector's own walls and
    // flats, pulled toward the whole map's mix.
    std::vector<std::array<float,3>> votes(numsectors,{0,0,0});
    auto vote=[&](int s,char cls,float weight) {
        if(cls=='t'||cls=='c'||cls=='z'||cls=='x')votes[s][0]+=weight;
        else if(cls=='h')votes[s][1]+=weight;
        else if(cls=='o')votes[s][2]+=weight;
    };
    std::vector<Edge> edges;
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        for(int side=0;side<2;++side) {
            if(line.sidenum[side]<0)continue;
            const side_t &sd=sides[line.sidenum[side]];
            const sector_t *front=sd.sector,*back=side?line.frontsector:line.backsector;
            if(back==front)back=nullptr; // self-referencing tricks: no wall
            int s=int(front-sectors);
            Edge e{};e.line=i;e.side=side;e.sector=s;
            const vertex_t *va=side?line.v2:line.v1,*vb=side?line.v1:line.v2;
            e.va=int(va-vertexes);e.vb=int(vb-vertexes);
            e.a={units(va->x),units(va->y)};e.b={units(vb->x),units(vb->y)};
            float ex=e.b.x-e.a.x,ey=e.b.y-e.a.y;e.length=std::hypot(ex,ey);
            if(e.length<1)continue;
            e.d={ex/e.length,ey/e.length};e.n={e.d.y,-e.d.x}; // The room lies to the right.
            float floor=floorZ(front),ceil=ceilZ(front);
            if(!back) {e.ceilWall=e.floorWall=true;e.ceilHeight=ceil-floor;e.ceilClass=e.floorClass=textureClass(sd.midtexture);}
            else {
                float bc=ceilZ(back),bf=floorZ(back);
                e.ceilWall=bc<ceil-1;e.ceilHeight=e.ceilWall?ceil-std::max(bc,floor):0;e.ceilClass=textureClass(sd.toptexture);
                e.floorWall=bf>floor+1;e.floorClass=textureClass(sd.bottomtexture);
                if(bc<=floor||bf>=ceil) {e.ceilWall=e.floorWall=true;e.ceilHeight=ceil-floor;}
            }
            char mid=textureClass(sd.midtexture);
            auto special=[](char c){return c=='s'||c=='d'||c=='l';};
            e.protectedWall=special(e.ceilClass)||special(e.floorClass)||special(mid)||moving[s]||(back&&moving[back-sectors])||
                (line.special&&(!back||special(mid)));
            e.computer=e.ceilClass=='c'||e.floorClass=='c'||(!back&&mid=='c');
            float weight=e.length/64;
            if(!back)vote(s,mid,weight);
            else {if(e.ceilWall)vote(s,e.ceilClass,weight);if(e.floorWall)vote(s,e.floorClass,weight);}
            edges.push_back(e);
        }
    }
    for(int s=0;s<numsectors;++s){vote(s,flatClass(sectors[s].floorpic),2);vote(s,flatClass(sectors[s].ceilingpic),2);}
    std::array<float,3> total{};
    for(const auto &v:votes)for(int k=0;k<3;++k)total[k]+=v[k];
    float sum=total[0]+total[1]+total[2];
    std::array<float,3> mapShare=sum>0?std::array<float,3>{total[0]/sum,total[1]/sum,total[2]/sum}:std::array<float,3>{0.4f,0.2f,0.4f};
    std::vector<std::array<float,3>> theme(numsectors);
    for(int s=0;s<numsectors;++s) {
        float local=votes[s][0]+votes[s][1]+votes[s][2];
        for(int k=0;k<3;++k)theme[s][k]=(votes[s][k]+mapShare[k]*4)/(local+4);
        // The hell share from the shared corruption gradient (corruption.cpp);
        // tech and stone keep their voted ratio in the rest.
        float hell=std::clamp((sectorCorruption(s)-0.15f)/0.7f,0.0f,1.0f),rest=theme[s][0]+theme[s][2];
        theme[s][1]=hell;
        if(rest>0){theme[s][0]*=(1-hell)/rest;theme[s][2]*=(1-hell)/rest;}
        else theme[s][2]=1-hell;
    }
    std::vector<std::pair<Point,Point>> guarded;
    for(const Edge &e:edges)if(e.protectedWall)guarded.push_back({e.a,e.b});
    auto guardDistance=[&](Point p) {
        float best=1e9f;
        for(const auto &g:guarded)best=std::min(best,segmentDistance(p,g.first,g.second));
        return best;
    };
    // Edges by sector and starting vertex, to walk round corners.
    std::unordered_map<uint64_t,std::vector<int>> starts;
    for(int i=0;i<(int)edges.size();++i)starts[(uint64_t)edges[i].sector<<32|(uint32_t)edges[i].va].push_back(i);
    auto liquid=[&](int s){return ((size_t)s<sectorMist.size()&&sectorMist[s].liquid)||Game_DamagingFloor(sectors[s].special)||flatClass(sectors[s].floorpic)=='q';};
    auto indoorStill=[&](int s){return !moving[s]&&sectors[s].ceilingpic!=skyflatnum;};

    struct Candidate { uint32_t order;int kind;float x,y,spacing;std::function<void()> place; };
    std::vector<Candidate> candidates;
    auto candidate=[&](int kind,uint32_t order,float x,float y,float spacing,std::function<void()> place) {
        candidates.push_back({order,kind,x,y,spacing,std::move(place)});
    };

    // 1. Cobwebs in concave ceiling corners.
    for(int i=0;i<(int)edges.size();++i) {
        const Edge &e1=edges[i];
        int s=e1.sector;
        if(!e1.ceilWall||e1.protectedWall||!indoorStill(s))continue;
        auto found=starts.find((uint64_t)s<<32|(uint32_t)e1.vb);
        if(found==starts.end())continue;
        for(int j:found->second) {
            const Edge &e2=edges[j];
            if(!e2.ceilWall||e2.protectedWall)continue;
            float cross=e1.d.x*e2.d.y-e1.d.y*e2.d.x;
            if(-cross<0.5f)continue; // a right turn of 30-150 degrees: an inside corner
            const auto &t=theme[s];
            float chance=(0.10f*t[0]+0.42f*t[2]+0.40f*t[1])*scale;
            uint32_t own=hash32(seed^(uint32_t)i*0x27d4eb2fu^(uint32_t)j*0x165667b1u);
            if(unit(own,1)>=chance)continue;
            float floor=floorZ(&sectors[s]),ceil=ceilZ(&sectors[s]);
            float r=std::min({11+17*unit(own,2),0.45f*std::min(e1.length,e2.length),0.9f*std::min(e1.ceilHeight,e2.ceilHeight)});
            float h=r*(0.7f+0.3f*unit(own,3));
            if(r<6||ceil-floor<72||ceil-h<floor+60)continue;
            Point v=e1.b;
            if(guardDistance(v)<40||!clearOf(v.x,v.y,0))continue;
            int variant=V_WEB+int(own%V_WEBS);
            Point d1=e1.d,d2=e2.d,n1=e1.n,n2=e2.n;
            candidate(K_WEB,own,v.x,v.y,24,[=]() {
                Card card;card.kind=K_WEB;card.sector=s;card.variant=variant;card.sprite=true;
                const Image &image=cardImage(variant,false);
                float inset=0.6f,top=ceil-0.4f;
                Point a={v.x-d1.x*r+n1.x*inset,v.y-d1.y*r+n1.y*inset},b={v.x+d2.x*r+n2.x*inset,v.y+d2.y*r+n2.y*inset};
                Point low={v.x+(n1.x+n2.x)*inset,v.y+(n1.y+n2.y)*inset};
                bool flip=own&64;
                card.first=staticVertices.size();
                auto add=[&](Point p,float z,float u,float t){Vertex out{};out.x=p.x;out.y=p.y;out.z=z;out.u=flip?image.width-u:u;out.v=t;out.mode=MODE_SPRITE;out.sunU=-1;staticVertices.push_back(out);};
                add(a,top,0,0);add(b,top,(float)image.width,0);add(low,ceil-h,image.width*0.5f,(float)image.height);
                card.count=3;
                card.x=v.x+(n1.x+n2.x)*r*0.3f;card.y=v.y+(n1.y+n2.y)*r*0.3f;card.z=ceil-h*0.4f;card.reach=r;card.hx=n1.x+n2.x;card.hy=n1.y+n2.y;
                addCheck(card,v.x,v.y,ceil-h*0.5f);addCheck(card,a.x,a.y,top-1);addCheck(card,b.x,b.y,top-1);
                cards.push_back(card);
            });
        }
    }
    // 1b. Web sheets along the wall/ceiling joint of narrow passages.
    for(int i=0;i<(int)edges.size();++i) {
        const Edge &e=edges[i];
        int s=e.sector;
        if(!e.ceilWall||e.protectedWall||e.length<40||!indoorStill(s))continue;
        const auto &t=theme[s];
        float chance=(0.22f*t[2]+0.22f*t[1]+0.05f*t[0])*scale;
        uint32_t own=hash32(seed^(uint32_t)i*0x9e3779b1u^0x5bd1e995u);
        if(unit(own,1)>=chance)continue;
        float floor=floorZ(&sectors[s]),ceil=ceilZ(&sectors[s]);
        float h=std::min(6+8*unit(own,2),e.ceilHeight*0.8f);
        if(ceil-floor<72||h<4)continue;
        float length=std::min(e.length-16,24+24*unit(own,3)),start=8+(e.length-16-length)*unit(own,4);
        if(length<16)continue;
        Point mid={e.a.x+e.d.x*(start+length*0.5f),e.a.y+e.d.y*(start+length*0.5f)};
        WallHit hit;
        if(!firstSolidWall(mid.x+e.n.x,mid.y+e.n.y,ceil-4,e.n.x,e.n.y,0,128,hit)||hit.t>112)continue; // not narrow
        Point p0={e.a.x+e.d.x*start,e.a.y+e.d.y*start},p1={e.a.x+e.d.x*(start+length),e.a.y+e.d.y*(start+length)};
        if(std::min(guardDistance(p0),guardDistance(p1))<32||!clearOf(mid.x,mid.y,0))continue;
        int variant=V_EDGE+int(own%V_EDGES);
        Point n=e.n;
        candidate(K_EDGEWEB,own,mid.x,mid.y,48,[=]() {
            Card card;card.kind=K_EDGEWEB;card.sector=s;card.variant=variant;card.sprite=true;
            const Image &image=cardImage(variant,false);
            float top=ceil-0.4f,out=h,inset=0.6f;
            card.first=staticVertices.size();
            auto vert=[&](Point p,float off,float z,float u,float t){Vertex o{};o.x=p.x+n.x*off;o.y=p.y+n.y*off;o.z=z;o.u=u;o.v=t;o.mode=MODE_SPRITE;o.sunU=-1;return o;};
            float w=(float)image.width,hgt=(float)image.height;
            quad(staticVertices,vert(p0,out,top,0,0),vert(p1,out,top,w,0),vert(p1,inset,ceil-h,w,hgt),vert(p0,inset,ceil-h,0,hgt));
            card.count=staticVertices.size()-card.first;
            card.x=mid.x+n.x*h*0.5f;card.y=mid.y+n.y*h*0.5f;card.z=ceil-h*0.5f;card.reach=length*0.5f+h;card.hx=n.x;card.hy=n.y;
            addCheck(card,mid.x,mid.y,ceil-h*0.5f);addCheck(card,p0.x,p0.y,ceil-1);addCheck(card,p1.x,p1.y,ceil-1);
            cards.push_back(card);
        });
    }
    // 2. Cables in tech rooms, by computer walls and tech panels.
    auto strand=[&](Card &card,const std::vector<std::array<float,3>> &points) {
        card.first=strandPoints.size();card.count=points.size();
        strandPoints.insert(strandPoints.end(),points.begin(),points.end());
        float lo[3]={1e9f,1e9f,1e9f},hi[3]={-1e9f,-1e9f,-1e9f};
        for(const auto &p:points)for(int k=0;k<3;++k){lo[k]=std::min(lo[k],p[k]);hi[k]=std::max(hi[k],p[k]);}
        card.x=(lo[0]+hi[0])*0.5f;card.y=(lo[1]+hi[1])*0.5f;card.z=(lo[2]+hi[2])*0.5f;
        card.reach=std::hypot(hi[0]-lo[0],hi[1]-lo[1],hi[2]-lo[2])*0.5f+4;
        for(size_t k=0;k<points.size()&&card.checkCount<3;k+=std::max<size_t>(1,points.size()/2))addCheck(card,points[k][0],points[k][1],points[k][2]);
    };
    auto catenary=[](std::array<float,3> a,std::array<float,3> b,float sag,int segments) {
        std::vector<std::array<float,3>> points;
        for(int k=0;k<=segments;++k) {
            float t=k/(float)segments;
            points.push_back({a[0]+(b[0]-a[0])*t,a[1]+(b[1]-a[1])*t,a[2]+(b[2]-a[2])*t-sag*4*t*(1-t)});
        }
        return points;
    };
    for(int i=0;i<(int)edges.size();++i) {
        const Edge &e=edges[i];
        int s=e.sector;
        if(!e.ceilWall||e.protectedWall||e.length<48||!indoorStill(s))continue;
        const auto &t=theme[s];
        if(e.ceilClass!='c'&&e.ceilClass!='t'&&!e.computer)continue;
        float chance=(e.computer?0.45f:0.09f*t[0])*scale;
        uint32_t own=hash32(seed^(uint32_t)i*0x85ebca77u^0xc2b2ae3du);
        if(unit(own,1)>=chance)continue;
        float floor=floorZ(&sectors[s]),ceil=ceilZ(&sectors[s]),room=ceil-floor;
        if(room<96)continue;
        float top=ceil-0.5f,along=8+(e.length-16)*unit(own,2);
        auto at=[&](float u,float off){return std::array<float,3>{e.a.x+e.d.x*u+e.n.x*off,e.a.y+e.d.y*u+e.n.y*off,top};};
        int color=unit(own,3)<0.7f?int(own>>8)%2:2+int(own>>9)%4;
        float pick=unit(own,4);
        std::vector<std::vector<std::array<float,3>>> runs;
        if(pick<0.2f) {
            // A loose end dangling from the ceiling, curling at the bottom.
            float length=std::min(10+26*unit(own,5),room-76),off=2+4*unit(own,6);
            if(length<8)continue;
            std::vector<std::array<float,3>> points;
            float swing=(unit(own,7)-0.5f)*6;
            for(int k=0;k<=5;++k) {
                float f=k/5.0f;auto p=at(along+swing*f*f,off+2*f*f);p[2]=top-length*f;points.push_back(p);
            }
            runs.push_back(points);
        } else if(pick<0.4f&&room>=104) {
            // Across a narrow corridor, wall to wall.
            auto a=at(along,1);
            WallHit hit;
            if(firstSolidWall(a[0],a[1],ceil-2,e.n.x,e.n.y,0,192,hit)&&hit.t>=48&&hit.t<=176&&
               sectorOf(a[0]+e.n.x*(hit.t-2),a[1]+e.n.y*(hit.t-2))==s) {
                std::array<float,3> b={a[0]+e.n.x*(hit.t-1.5f),a[1]+e.n.y*(hit.t-1.5f),top};
                float sag=std::min(8+16*unit(own,5),room-84);
                if(sag>2)runs.push_back(catenary(a,b,sag,10));
            }
        }
        if(runs.empty()) {
            // Along the wall between two anchors, sometimes a pair.
            float span=std::min(e.length-16,32+64*unit(own,5)),u0=8+(e.length-16-span)*unit(own,6),off=2.5f+4*unit(own,7);
            float sag=std::min(5+12*unit(own,8),room-80);
            if(span<24||sag<2)continue;
            runs.push_back(catenary(at(u0,off),at(u0+span,off),sag,8));
            if(unit(own,9)<0.35f)runs.push_back(catenary(at(u0+2,off+1.5f),at(u0+span-3,off+1.5f),sag*0.7f,8));
        }
        bool ok=true;
        for(const auto &run:runs)for(const auto &p:run)ok=ok&&guardDistance({p[0],p[1]})>=24&&clearOf(p[0],p[1],0);
        if(!ok)continue;
        auto mid=runs[0][runs[0].size()/2];
        for(size_t r=0;r<runs.size();++r) {
            auto points=runs[r];int variant=V_CABLE+(r?(color+3)%V_CABLES:color);
            Point n=e.n;
            candidate(K_CABLE,own+(uint32_t)r,mid[0],mid[1],r?0:40,[=]() {
                Card card;card.kind=K_CABLE;card.sector=s;card.variant=variant;card.sprite=true;card.width=1.6f;card.texScale=1;card.hx=n.x;card.hy=n.y;
                strand(card,points);cards.push_back(card);
            });
        }
    }
    // 3. Chains from hell and corrupted ceilings.
    for(int i=0;i<(int)edges.size();++i) {
        const Edge &e=edges[i];
        int s=e.sector;
        if(e.protectedWall||e.length<48||!indoorStill(s))continue;
        const auto &t=theme[s];
        if(t[1]<0.3f)continue;
        float chance=0.28f*t[1]*scale;
        uint32_t own=hash32(seed^(uint32_t)i*0xcc9e2d51u^0x1b873593u);
        if(unit(own,1)>=chance)continue;
        float floor=floorZ(&sectors[s]),ceil=ceilZ(&sectors[s]),room=ceil-floor;
        if(room<112)continue;
        int count=1+(unit(own,2)<0.35f);
        for(int k=0;k<count;++k) {
            float along=12+(e.length-24)*unit(own,3+k),off=12+28*unit(own,5+k);
            float x=e.a.x+e.d.x*along+e.n.x*off,y=e.a.y+e.d.y*along+e.n.y*off;
            float length=std::min(20+36*unit(own,7+k),room-84);
            if(length<12||sectorOf(x,y)!=s||guardDistance({x,y})<32||!clearOf(x,y,0))continue;
            bool hook=unit(own,9+k)<0.3f;
            std::vector<std::array<float,3>> points={{x,y,ceil},{x,y,ceil-length}};
            Point n=e.n;
            candidate(K_CHAIN,own+(uint32_t)k*7u,x,y,32,[=]() {
                Card card;card.hx=n.x;card.hy=n.y;card.kind=K_CHAIN;card.sector=s;card.variant=V_CHAIN;card.sprite=true;card.width=6;card.texScale=1;card.hook=hook;
                strand(card,points);cards.push_back(card);
            });
        }
    }
    // 4. Floor debris along walls and in corners.
    auto debrisVariant=[&](int s,uint32_t own) {
        const auto &t=theme[s];
        float total=t[0]+t[1]+t[2],r=unit(own,20)*total,pick=unit(own,21);
        if(r<t[0])return pick<0.45f?V_PAPER+int(own%V_PAPERS):pick<0.8f?V_LITTER+int((own>>3)%V_LITTERS):V_DUST;
        if(r<t[0]+t[1])return pick<0.45f?V_BONE+int(own%V_BONES):pick<0.85f?V_ASH+int((own>>3)%V_ASHES):V_PEBBLE;
        return pick<0.4f?V_PEBBLE:pick<0.8f?V_DUST:V_LITTER+int((own>>3)%V_LITTERS);
    };
    auto debrisAt=[&](int s,float x,float y,uint32_t own) {
        if(sectorOf(x,y)!=s||guardDistance({x,y})<24||!clearOf(x,y,8))return;
        int variant=debrisVariant(s,own);
        float size=0.7f+0.4f*unit(own,22),angle=(int)(own%360)*doomPi/180;
        bool flip=own&1024;
        candidate(K_DEBRIS,own,x,y,10,[=]() {
            Card card;card.kind=K_DEBRIS;card.sector=s;card.variant=variant;
            const Image &image=cardImage(variant,false);
            float hu=image.width*0.5f*size,hv=image.height*0.5f*size;
            flatCard(card,x,y,hu,hv,angle,1/size,1/size,image,flip);
            if(card.count)cards.push_back(card);
        });
    };
    auto floorOk=[&](int s){return !moving[s]&&sectors[s].floorpic!=skyflatnum&&!liquid(s);};
    for(int i=0;i<(int)edges.size();++i) {
        const Edge &e=edges[i];
        int s=e.sector;
        if(!e.floorWall||!floorOk(s))continue;
        const auto &t=theme[s];
        float chance=(0.10f*t[0]+0.10f*t[1]+0.05f*t[2])*scale*(sectors[s].ceilingpic==skyflatnum?0.5f:1.0f);
        for(float along=20;along<e.length-8;along+=40) {
            uint32_t own=hash32(seed^(uint32_t)i*0x2c1b3c6du^(uint32_t)(along*16)^0x297a2d39u);
            if(unit(own,1)>=chance)continue;
            float off=3+12*unit(own,2),u=along+(unit(own,3)-0.5f)*24;
            debrisAt(s,e.a.x+e.d.x*u+e.n.x*off,e.a.y+e.d.y*u+e.n.y*off,own);
        }
        // Inside floor corners collect a small cluster.
        auto found=starts.find((uint64_t)s<<32|(uint32_t)e.vb);
        if(found==starts.end())continue;
        for(int j:found->second) {
            const Edge &e2=edges[j];
            if(!e2.floorWall||-(e.d.x*e2.d.y-e.d.y*e2.d.x)<0.5f)continue;
            uint32_t own=hash32(seed^(uint32_t)i*0x7feb352du^(uint32_t)j*0x846ca68bu);
            if(unit(own,1)>=(0.30f*t[0]+0.30f*t[1]+0.18f*t[2])*scale)continue;
            int pieces=2+(unit(own,2)<0.4f);
            for(int k=0;k<pieces;++k) {
                uint32_t piece=hash32(own+(uint32_t)k*0x9e3779b9u);
                float a=4+12*unit(piece,3),b=4+12*unit(piece,4);
                debrisAt(s,e.b.x+e.n.x*a+e2.n.x*b,e.b.y+e.n.y*a+e2.n.y*b,piece);
            }
        }
    }
    // 5. Posters on tech walls, warning stripes by hazards.
    for(int i=0;i<(int)edges.size();++i) {
        const Edge &e=edges[i];
        int s=e.sector;
        const line_t &line=lines[e.line];
        if(line.backsector||e.protectedWall||e.length<64||moving[s]||e.ceilClass!='t')continue;
        const auto &t=theme[s];
        if(t[0]<0.5f)continue;
        uint32_t own=hash32(seed^(uint32_t)i*0x68e31da4u^0xb5297a4du);
        if(unit(own,1)>=0.06f*t[0]*scale)continue;
        float floor=floorZ(&sectors[s]),ceil=ceilZ(&sectors[s]);
        float w=16+8*unit(own,2),h=w*4/3,along=w*0.5f+16+(e.length-w-32)*unit(own,3),zc=floor+52+12*unit(own,4);
        if(ceil-floor<80||zc+h*0.5f>ceil-4)continue;
        Point c={e.a.x+e.d.x*along,e.a.y+e.d.y*along};
        if(guardDistance(c)<48||!clearOf(c.x,c.y,0))continue;
        int variant=V_POSTER+int(own%V_POSTERS);
        int lineIndex=e.line,side=e.side;Point a=e.a,d=e.d,n=e.n;
        candidate(K_POSTER,own,c.x,c.y,192,[=]() {
            Card card;card.kind=K_POSTER;card.sector=s;card.variant=variant;card.line=lineIndex;card.side=side;
            const Image &image=cardImage(variant,false);
            card.first=staticVertices.size();
            auto vert=[&](float u,float z,float tu,float tv) {
                Vertex o{};o.x=a.x+d.x*u;o.y=a.y+d.y*u;o.z=z;o.u=tu;o.v=tv;o.mode=sectorMode(&sectors[s]);o.sunU=-1;
                bakeWallCoordinates(lines[lineIndex],side,u,o);
                return o;
            };
            float u0=along-w*0.5f,u1=along+w*0.5f,z0=zc-h*0.5f,z1=zc+h*0.5f,tw=(float)image.width,th=(float)image.height;
            quad(staticVertices,vert(u0,z1,0,0),vert(u1,z1,tw,0),vert(u1,z0,tw,th),vert(u0,z0,0,th));
            card.count=staticVertices.size()-card.first;
            card.x=c.x;card.y=c.y;card.z=zc;card.reach=h;card.nx=n.x;card.ny=n.y;card.hx=n.x;card.hy=n.y;
            addCheck(card,c.x,c.y,zc);addCheck(card,c.x-n.x,c.y-n.y,zc);
            cards.push_back(card);
        });
    }
    for(int i=0;i<(int)edges.size();++i) {
        const Edge &e=edges[i];
        int s=e.sector;
        const line_t &line=lines[e.line];
        const sector_t *back=e.side?line.frontsector:line.backsector;
        if(!back||e.length<24||!floorOk(s)||theme[s][0]<0.4f)continue;
        int b=int(back-sectors);
        if(!liquid(b)||moving[b]||floorZ(back)>floorZ(&sectors[s]))continue;
        uint32_t own=hash32(seed^(uint32_t)i*0x1b56c4e9u^0x3c6ef372u);
        if(unit(own,1)>=0.6f*scale)continue;
        float mx=(e.a.x+e.b.x)*0.5f+e.n.x*2.5f,my=(e.a.y+e.b.y)*0.5f+e.n.y*2.5f;
        if(guardDistance({mx,my})<16||!clearOf(mx,my,0))continue;
        float length=e.length,angle=std::atan2(e.d.y,e.d.x);
        candidate(K_STRIPE,own,mx,my,0,[=]() {
            Card card;card.kind=K_STRIPE;card.sector=s;card.variant=V_STRIPE;
            const Image &image=cardImage(V_STRIPE,false);
            flatCard(card,mx,my,length*0.5f,2.5f,angle,1,image.height/5.0f,image,false);
            if(card.count)cards.push_back(card);
        });
    }
    // 6. [personal] Research clutter: broken glass and papers in labs and
    // offices (computeResearch), more by computers, desks, doors and corpses,
    // along walls and in corners; trails of dropped sheets down a few
    // corridors; glass blown in under windows (outside too).
    if(rscale>0) {
        const auto &rooms=computeResearch();
        auto score=[&](int s){return s>=0&&s<(int)rooms.size()?rooms[s].score:0.0f;};
        const float random=std::numeric_limits<float>::quiet_NaN();
        auto researchAt=[&](int s,float x,float y,uint32_t own,int type,float angle,float guard) {
            if(s<0||s>=numsectors||sectorOf(x,y)!=s||!floorOk(s)||guardDistance({x,y})<guard||!clearOf(x,y,8))return;
            if(type!=R_GLASS&&type!=R_BLOWN&&type!=R_BLOODY&&unit(own,31)<rooms[s].burnt*0.9f)type=R_BURNT;
            int variant=researchBase[type]+int((own>>5)%(uint32_t)researchVariants[type]);
            float size=type==R_BLOWN?1.0f:type==R_FAN?0.95f+0.2f*unit(own,22):0.95f+0.35f*unit(own,22);
            if(angle!=angle)angle=(int)(own%360)*doomPi/180;
            bool flip=type!=R_BLOWN&&(own&1024);
            int kind=type<=R_BLOWN?K_GLASS:K_PAPERS;
            candidate(kind,own,x,y,type==R_BLOWN?20:type==R_FAN?16:9,[=]() {
                Card card;card.kind=kind;card.sector=s;card.variant=variant;card.rtype=type;
                const Image &image=cardImage(variant,false);
                float hu=image.width*0.5f*size,hv=image.height*0.5f*size;
                flatCard(card,x,y,hu,hv,angle,1/size,1/size,image,flip);
                if(card.count)cards.push_back(card);
            });
        };
        auto paperType=[&](uint32_t own,bool desk) {
            float u=unit(own,30);
            if(desk)return u<0.32f?R_FAN:u<0.55f?R_SHEET:u<0.68f?R_CLIP:u<0.82f?R_FOLDER:R_SCRAP;
            return u<0.45f?R_SHEET:u<0.72f?R_SCRAP:u<0.84f?R_FAN:u<0.93f?R_FOLDER:R_CLIP;
        };
        // 6a. Wall feet: computer walls and desks (smashed screens, spilled
        // files), crates, then any wall of a research room; corners collect more.
        for(int i=0;i<(int)edges.size();++i) {
            const Edge &e=edges[i];
            int s=e.sector;
            float sc=score(s);
            if(!e.floorWall||e.protectedWall||sc<=0.02f||!floorOk(s))continue;
            bool computer=e.floorClass=='c',crate=e.floorClass=='x';
            float chance=(computer?0.42f:crate?0.10f:0.07f)*sc*rscale,step=computer?28.0f:40.0f;
            for(float along=step*0.5f;along<e.length-6;along+=step) {
                uint32_t own=hash32(seed^(uint32_t)i*0x6b43a9b5u^(uint32_t)(along*16)^0x1d8e4e27u);
                if(unit(own,1)>=chance)continue;
                float off=3+11*unit(own,2),u=along+(unit(own,3)-0.5f)*step*0.6f;
                int type=computer&&unit(own,4)<0.4f?R_GLASS:paperType(own,computer||crate);
                if(type==R_GLASS)off=2+6*unit(own,2);
                researchAt(s,e.a.x+e.d.x*u+e.n.x*off,e.a.y+e.d.y*u+e.n.y*off,own,type,random,24);
                if(unit(own,5)<0.35f) { // a second piece beside the first
                    uint32_t next=hash32(own^0x2f6b1e3du);
                    float u2=u+(unit(next,1)-0.5f)*20,off2=off+4+10*unit(next,2);
                    researchAt(s,e.a.x+e.d.x*u2+e.n.x*off2,e.a.y+e.d.y*u2+e.n.y*off2,next,unit(next,3)<0.5f?R_SCRAP:paperType(next,false),random,24);
                }
            }
            auto found=starts.find((uint64_t)s<<32|(uint32_t)e.vb);
            if(found==starts.end())continue;
            for(int j:found->second) {
                const Edge &e2=edges[j];
                if(!e2.floorWall||e2.protectedWall||-(e.d.x*e2.d.y-e.d.y*e2.d.x)<0.5f)continue;
                uint32_t own=hash32(seed^(uint32_t)i*0x5f356495u^(uint32_t)j*0x2c1b3c6du);
                if(unit(own,1)>=0.4f*sc*rscale)continue;
                int pieces=2+(unit(own,2)<0.5f);
                for(int k=0;k<pieces;++k) {
                    uint32_t piece=hash32(own+(uint32_t)k*0x9e3779b9u);
                    float a=4+16*unit(piece,3),b=4+16*unit(piece,4);
                    int type=k==0&&unit(piece,5)<0.3f?R_FAN:unit(piece,6)<0.45f?R_SCRAP:paperType(piece,false);
                    researchAt(s,e.b.x+e.n.x*a+e2.n.x*b,e.b.y+e.n.y*a+e2.n.y*b,piece,type,random,24);
                }
            }
        }
        // 6b. Dropped in doorways: a sheet, scraps, a crunch of glass, a
        // little way into the room (doors stay clear).
        for(int i=0;i<(int)edges.size();++i) {
            const Edge &e=edges[i];
            int s=e.sector;
            const line_t &line=lines[e.line];
            const sector_t *back=e.side?line.frontsector:line.backsector;
            if(!back||back==&sectors[s]||!moving[back-sectors]||e.length<32)continue;
            int special=line.special;
            bool door=special==1||special==26||special==27||special==28||(special>=31&&special<=34)||special==117||special==118||e.ceilClass=='d';
            float sc=score(s);
            if(!door||sc<=0.05f||!floorOk(s))continue;
            uint32_t own=hash32(seed^(uint32_t)i*0x7a1f2b3cu^0x44d8a1e5u);
            if(unit(own,1)>=0.55f*sc*rscale)continue;
            int pieces=1+(unit(own,2)<0.5f);
            for(int k=0;k<pieces;++k) {
                uint32_t piece=hash32(own+(uint32_t)k*0x85ebca6bu);
                float depth=34+28*unit(piece,3),u=e.length*(0.15f+0.7f*unit(piece,4));
                int type=unit(piece,5)<0.35f?R_GLASS:unit(piece,6)<0.5f?R_SCRAP:R_SHEET;
                researchAt(s,e.a.x+e.d.x*u+e.n.x*depth,e.a.y+e.d.y*u+e.n.y*depth,piece,type,random,28);
            }
        }
        // 6c. Flight trails: sheets dropped down the middle of a corridor.
        {
            std::vector<int> order(edges.size());
            for(int i=0;i<(int)order.size();++i)order[i]=i;
            std::sort(order.begin(),order.end(),[&](int a,int b){return hash32(seed^(uint32_t)a*0x3c6ef372u)<hash32(seed^(uint32_t)b*0x3c6ef372u);});
            int trails=0,maxTrails=std::max(1,(int)std::lround(4*rscale));
            for(int i:order) {
                if(trails>=maxTrails)break;
                const Edge &e=edges[i];
                int s=e.sector;
                float sc=score(s);
                if(!e.floorWall||e.protectedWall||e.length<160||sc<0.3f||!floorOk(s))continue;
                uint32_t own=hash32(seed^(uint32_t)i*0x3c6ef372u^0x9b05688cu);
                if(unit(own,1)>=0.2f*sc*rscale)continue;
                Point mid={e.a.x+e.d.x*e.length*0.5f,e.a.y+e.d.y*e.length*0.5f};
                WallHit hit;
                if(!firstSolidWall(mid.x+e.n.x,mid.y+e.n.y,floorZ(&sectors[s])+24,e.n.x,e.n.y,0,192,hit)||hit.t<48||hit.t>160)continue; // not a corridor
                float length=std::min(e.length-32,96+160*unit(own,2)),u0=16+(e.length-32-length)*unit(own,3);
                bool reverse=own&2048;
                int n=0;
                for(float t=0;t<=length;t+=18+18*unit(own,(uint32_t)(10+n)),++n) {
                    uint32_t piece=hash32(own^(uint32_t)(n+1)*0x9e3779b9u);
                    float across=hit.t*(0.5f+(unit(piece,2)-0.5f)*0.5f),along=u0+(reverse?length-t:t);
                    float angle=std::atan2(e.d.y,e.d.x)+(unit(piece,3)-0.5f)*1.6f;
                    researchAt(s,e.a.x+e.d.x*along+e.n.x*across,e.a.y+e.d.y*along+e.n.y*across,piece,unit(piece,4)<0.55f?R_SHEET:R_SCRAP,angle,24);
                }
                ++trails;
            }
        }
        // 6d. Glass blown in under windows, a few pieces further in, and
        // some outside.
        for(int i=0;i<windowPaneCount();++i) {
            PaneView p;
            if(!windowPane(i,p))continue;
            uint32_t own=hash32(seed^(uint32_t)p.line*0x1b873593u^0x6a09e667u);
            if(unit(own,1)>=std::min(1.0f,(p.broken?0.95f:0.6f)*rscale))continue;
            float ex=p.bx-p.ax,ey=p.by-p.ay,len=std::hypot(ex,ey);
            if(len<16)continue;
            ex/=len;ey/=len;
            float angle=std::atan2(ey,ex);
            if(-ey*p.inX+ex*p.inY>0)angle+=doomPi; // the card's top edge to the wall
            int count=std::max(1,(int)(len/40));
            for(int k=0;k<count;++k) {
                uint32_t piece=hash32(own+(uint32_t)k*0x632be5abu);
                float u=len*(k+0.5f)/count+(unit(piece,1)-0.5f)*8,depth=12+3*unit(piece,2);
                float x=p.ax+ex*u+p.inX*depth,y=p.ay+ey*u+p.inY*depth;
                researchAt(sectorOf(x,y),x,y,piece,R_BLOWN,angle,24);
                if(unit(piece,3)<0.6f) {
                    float d2=30+30*unit(piece,4),x2=p.ax+ex*(u+(unit(piece,5)-0.5f)*30)+p.inX*d2,y2=p.ay+ey*(u+(unit(piece,5)-0.5f)*30)+p.inY*d2;
                    researchAt(sectorOf(x2,y2),x2,y2,hash32(piece^0x11u),R_GLASS,random,24);
                }
                if(unit(piece,6)<0.4f) {
                    float d3=10+14*unit(piece,7),x3=p.ax+ex*u-p.inX*d3,y3=p.ay+ey*u-p.inY*d3;
                    researchAt(sectorOf(x3,y3),x3,y3,hash32(piece^0x22u),R_GLASS,random,24);
                }
            }
        }
        // 6e. Papers left on desk tops (console flats).
        std::vector<std::array<float,4>> box(numsectors,{1e9f,1e9f,-1e9f,-1e9f});
        for(const Edge &e:edges){auto &b=box[e.sector];b[0]=std::min(b[0],e.a.x);b[1]=std::min(b[1],e.a.y);b[2]=std::max(b[2],e.a.x);b[3]=std::max(b[3],e.a.y);}
        for(int s=0;s<numsectors;++s) {
            if(flatClass(sectors[s].floorpic)!='c'||!floorOk(s)||sectors[s].ceilingpic==skyflatnum||box[s][2]<box[s][0])continue;
            uint32_t own=hash32(seed^(uint32_t)s*0x2545f491u^0x5851f42du);
            if(unit(own,1)>=std::min(1.0f,0.6f*rscale*episodeResearch()))continue;
            int pieces=1+(unit(own,2)<0.4f);
            for(int k=0;k<pieces;++k) {
                uint32_t piece=hash32(own+(uint32_t)k*0x9e3779b9u);
                float x=box[s][0]+(box[s][2]-box[s][0])*(0.2f+0.6f*unit(piece,3)),y=box[s][1]+(box[s][3]-box[s][1])*(0.2f+0.6f*unit(piece,4));
                float u=unit(piece,5);
                researchAt(s,x,y,piece,u<0.4f?R_SHEET:u<0.6f?R_CLIP:u<0.8f?R_FOLDER:R_SCRAP,random,24);
            }
        }
        // 6f. Blood-stained papers by corpses in research rooms.
        if(lump>=0) {
            int length=W_LumpLength(lump+ML_THINGS);
            const unsigned char *data=(const unsigned char*)W_CacheLumpNum(lump+ML_THINGS,PU_CACHE);
            for(int i=0;i+10<=length;i+=10) {
                auto read=[&](int o){return (int)(short)(data[i+o]|data[i+o+1]<<8);};
                int type=read(6),flags=read(8);
                if(!(type==10||type==12||type==15||(type>=18&&type<=22)||type==24)||(flags&16))continue;
                float tx=(float)read(0),ty=(float)read(2);
                int s=sectorOf(tx,ty);
                if(score(s)<=0.05f)continue;
                uint32_t own=hash32(seed^(uint32_t)i*0x94d049bbu^0xbf58476du);
                if(unit(own,1)>=std::min(1.0f,0.7f*rscale))continue;
                int pieces=1+(unit(own,2)<0.5f);
                for(int k=0;k<pieces;++k) {
                    uint32_t piece=hash32(own+(uint32_t)k*0x27d4eb2fu);
                    float a=unit(piece,3)*2*doomPi,d=16+20*unit(piece,4),x=tx+std::cos(a)*d,y=ty+std::sin(a)*d;
                    researchAt(sectorOf(x,y),x,y,piece,unit(piece,5)<0.7f?R_BLOODY:R_SHEET,random,24);
                }
            }
        }
    }
    // 7. [personal] Stone debris: sand, gravel, grit, scree and corner heaps by stony walls.
    if(sscale>0)placeStoneCards(edges,starts,seed,sscale,floorOk,guardDistance,clearOf,candidate);
    // Take candidates in hashed order, within each kind's cap and spacing.
    const int caps[K_KINDS]={90,30,48,40,220,12,40,70,200,170};
    std::sort(candidates.begin(),candidates.end(),[](const Candidate &a,const Candidate &b){return a.order!=b.order?a.order<b.order:a.kind<b.kind;});
    std::vector<std::vector<Point>> placed(K_KINDS);
    for(const Candidate &c:candidates) {
        int cap=std::min(600,(int)std::lround(caps[c.kind]*(c.kind==K_STONE?sscale:c.kind>=K_GLASS?rscale:scale)));
        if(kindCounts[c.kind]>=cap)continue;
        bool apart=true;
        if(c.spacing>0)for(Point p:placed[c.kind])if(std::hypot(p.x-c.x,p.y-c.y)<c.spacing){apart=false;break;}
        if(!apart)continue;
        size_t before=cards.size();
        c.place();
        if(cards.size()>before){++kindCounts[c.kind];placed[c.kind].push_back({c.x,c.y});}
    }
    if(M_CheckParm((char*)"-detailcardslog"))for(const Card &card:cards)
    {
        // A view for -renderview: out into the room, eye height, aimed at the card.
        float hl=std::hypot(card.hx,card.hy),dist=card.kind==K_DEBRIS||card.kind==K_STRIPE||card.kind>=K_GLASS?72:112;
        float vx=card.x+(hl>0?card.hx/hl:1)*dist,vy=card.y+(hl>0?card.hy/hl:0)*dist;
        float eye=floorZ(&sectors[sectorOf(vx,vy)])+41,angle=std::atan2(card.y-vy,card.x-vx)*180/doomPi;
        float pitch=std::atan2(card.z-eye,std::hypot(card.x-vx,card.y-vy))*180/doomPi;
        fprintf(stderr,"3D detail card: kind %d variant %d sector %d at %.0f %.0f %.0f view %.0f %.0f %.0f %.0f\n",card.kind,card.variant,card.sector,card.x,card.y,card.z,vx,vy,angle,pitch);
    }
    fprintf(stderr,"3D detail cards: map hash %08x, webs %d, web sheets %d, cables %d, chains %d, debris %d, posters %d, stripes %d.\n",
            seed,kindCounts[K_WEB],kindCounts[K_EDGEWEB],kindCounts[K_CABLE],kindCounts[K_CHAIN],kindCounts[K_DEBRIS],kindCounts[K_POSTER],kindCounts[K_STRIPE]);
    if(sscale>0) {
        std::string summary;
        for(int t=0;t<SC_TYPES;++t){summary+=t?", ":" ";summary+=stoneCardNames[t];summary+=' ';summary+=std::to_string(stoneCardCounts[t]);}
        fprintf(stderr,"3D stone debris (cards): %d of %d:%s.\n",kindCounts[K_STONE],std::min(600,(int)std::lround(caps[K_STONE]*sscale)),summary.c_str());
    }
    if(rscale>0) {
        std::array<int,R_TYPES> counts{};
        for(const Card &card:cards)if(card.rtype>=0)++counts[card.rtype];
        std::string summary;
        for(int t=0;t<R_TYPES;++t){summary+=t?", ":" ";summary+=researchNames[t];summary+=' ';summary+=std::to_string(counts[t]);}
        int rooms=0;for(const ResearchSector &r:computeResearch())rooms+=r.score>=0.3f;
        fprintf(stderr,"3D research clutter (cards): %d research sectors,%s.\n",rooms,summary.c_str());
    }
}

// The light a hanging card takes, as sprites do: baked once per bake (and
// its lamp tint), the sector's light, seams and flow each frame.
void refreshBaked() {
    unsigned key=lightBakeSerial*2654435761u^staticSerial^(settings.bakedLights?1u:0u);
    if(key==bakedKey)return;
    bakedKey=key;
    for(Card &card:cards) {
        if(!card.sprite)continue;
        StaticSample statics;
        const sector_t *sector=&sectors[card.sector];
        card.baked=bakedLightAt(card.x,card.y,card.z,sector,&statics);
        card.tint=packedLampTint(statics,lighting(sector));
    }
}
// Solid maps: a card goes once a crater reaches it.
void refreshHidden() {
    const lab::MapWorld *world=SV_MapWorld();
    unsigned revision=world?world->revision():0;
    if(revision==hiddenRevision)return;
    hiddenRevision=revision;
    for(Card &card:cards) {
        card.hidden=false;
        if(!world)continue;
        for(int k=0;k<card.checkCount&&!card.hidden;++k)card.hidden=SV_Edited(card.checks[k][0],card.checks[k][1],card.checks[k][2])!=0;
    }
}
} // namespace

void buildDetailCards(const Uniforms &camera) {
    if(!(settings.detailCards||researchAmount()>0||stoneCardAmount()>0)||gamestate!=GS_LEVEL||levelSerial!=r_levelserial||floors.empty()||sectorFloors.size()<(size_t)numsectors||SV_Scene())return;
    // [personal] Research clutter puts glass under windows: build again once the panes are known.
    unsigned panes=researchAmount()>0?windowPaneSerial():~0u;
    if(builtLevel!=r_levelserial||builtKey!=settingsKey()||builtPanes!=panes) {builtLevel=r_levelserial;builtKey=settingsKey();builtPanes=panes;build();}
    if(cards.empty())return;
    refreshBaked();refreshHidden();
    const bool debug=settings.autoDetailDebug!=0;
    const float ex=camera.eye[0],ey=camera.eye[1],ez=camera.eye[2];
    const float fx=camera.forward[0],fy=camera.forward[1],fz=camera.forward[2];
    for(const Card &card:cards) {
        if(card.hidden)continue;
        float dx=card.x-ex,dy=card.y-ey,dz=card.z-ez,distance=std::sqrt(dx*dx+dy*dy+dz*dz);
        float limit=card.kind==K_DEBRIS||card.kind>=K_GLASS?768:card.kind==K_STRIPE||card.kind==K_POSTER?1280:1536;
        if(distance-card.reach>limit||dx*fx+dy*fy+dz*fz<-card.reach)continue;
        const sector_t *sector=&sectors[card.sector];
        Image &image=card.kind==K_STONE?stoneCardImage(card.variant,debug):cardImage(card.variant,debug);
        auto &out=batches[card.kind==K_STONE?stoneCardKey(card.variant,debug):detailKeyBase+card.variant+(debug?256:0)];
        if(!card.sprite) {
            // Lit like the surface under it; lifted off it with distance.
            if(card.nz>0&&ez<card.z)continue;                                              // under the floor
            if(card.nz==0&&card.nx*(ex-card.x)+card.ny*(ey-card.y)<=0)continue;            // behind the wall
            float light=debug?1:lighting(sector),lift=decalLift(card.x,card.y,camera)+(card.nz>0?0:0.25f);
            if(card.kind==K_POSTER&&!debug) {
                if(std::abs(card.nx)<0.01f)light=std::max(0.1f,light-0.04f);
                if(std::abs(card.ny)<0.01f)light=std::min(1.0f,light+0.04f);
            }
            for(size_t k=0;k<card.count;++k) {
                Vertex v=staticVertices[card.first+k];
                v.x+=card.nx*lift;v.y+=card.ny*lift;v.z+=card.nz*lift;v.light=light;
                if(card.nz>0)v.z+=groundReliefAt(v.x,v.y,card.sector); // [personal] sits in the ground's hollows
                out.push_back(v);
            }
            continue;
        }
        // Sprite-lit: the sector's light through seams, flow and sun, the
        // baked light and nearby dynamic lights as one increment.
        float light=1;std::array<float,3> pulse{};unsigned tint=0xFFFFFFFFu;
        if(!debug) {
            light=sunLightAt(card.x,card.y,sector,flowLightAt(card.x,card.y,sector,seamLightAt(card.x,card.y,sector,lighting(sector))));
            pulse=card.baked;tint=card.tint;
            for(unsigned n=0;n<flashes.count;++n) {
                if(fogOnly[n])continue;
                const Flash &f=flashes.lights[n];
                float amount=flashAt(card.x,card.y,card.z,f)*(1-(bakedLightsActive?f.baked:0));
                for(int c=0;c<3;++c)pulse[c]+=amount*f.color[c];
            }
        }
        auto lit=[&](Vertex v){v.light=light;v.red=pulse[0];v.green=pulse[1];v.blue=pulse[2];v.lampTint=tint;v.mode=MODE_SPRITE;v.sunU=-1;return v;};
        if(card.kind==K_WEB||card.kind==K_EDGEWEB) {
            for(size_t k=0;k<card.count;++k)out.push_back(lit(staticVertices[card.first+k]));
            continue;
        }
        // Strands: ribbons turned to face the eye about their own run.
        float half=card.width*0.5f,tw=(float)image.width;
        float along=0;
        auto ribbon=[&](std::vector<Vertex> &to,const std::array<float,3> &p0,const std::array<float,3> &p1,float v0,float v1,float hw,float uw) {
            float sx=p1[0]-p0[0],sy=p1[1]-p0[1],sz=p1[2]-p0[2];
            float mx=(p0[0]+p1[0])*0.5f-ex,my=(p0[1]+p1[1])*0.5f-ey,mz=(p0[2]+p1[2])*0.5f-ez;
            float rx=sy*mz-sz*my,ry=sz*mx-sx*mz,rz=sx*my-sy*mx,rl=std::sqrt(rx*rx+ry*ry+rz*rz);
            if(rl<1e-4f){rx=-my;ry=mx;rz=0;rl=std::max(1e-4f,std::hypot(mx,my));}
            rx*=hw/rl;ry*=hw/rl;rz*=hw/rl;
            auto vert=[&](const std::array<float,3> &p,float side,float u,float v){Vertex o{};o.x=p[0]+rx*side;o.y=p[1]+ry*side;o.z=p[2]+rz*side;o.u=u;o.v=v;return lit(o);};
            quad(to,vert(p0,-1,0,v0),vert(p0,1,uw,v0),vert(p1,1,uw,v1),vert(p1,-1,0,v1));
        };
        const auto *points=&strandPoints[card.first];
        for(size_t k=0;k+1<card.count;++k) {
            const auto &p0=points[k],&p1=points[k+1];
            float length=std::sqrt((p1[0]-p0[0])*(p1[0]-p0[0])+(p1[1]-p0[1])*(p1[1]-p0[1])+(p1[2]-p0[2])*(p1[2]-p0[2]));
            // Texture rows run along the strand; split where it wraps.
            float remaining=length,start=0;
            while(remaining>0.01f) {
                float row=std::fmod(along,(float)image.height),piece=std::min(remaining,(image.height-row)/card.texScale);
                float t0=start/length,t1=(start+piece)/length;
                std::array<float,3> a={p0[0]+(p1[0]-p0[0])*t0,p0[1]+(p1[1]-p0[1])*t0,p0[2]+(p1[2]-p0[2])*t0};
                std::array<float,3> b={p0[0]+(p1[0]-p0[0])*t1,p0[1]+(p1[1]-p0[1])*t1,p0[2]+(p1[2]-p0[2])*t1};
                ribbon(out,a,b,row,row+piece*card.texScale,half,tw);
                along+=piece*card.texScale;start+=piece;remaining-=piece;
            }
        }
        if(card.hook) {
            const Image &hook=cardImage(V_HOOK,debug);
            const auto &end=points[card.count-1];
            std::array<float,3> top={end[0],end[1],end[2]+1},bottom={end[0],end[1],end[2]+1-(float)hook.height};
            ribbon(batches[detailKeyBase+V_HOOK+(debug?256:0)],top,bottom,0,(float)hook.height,hook.width*0.5f,(float)hook.width);
        }
    }
}
void detailCardsShutdown() {
    cards.clear();staticVertices.clear();strandPoints.clear();nearestCache.clear();
    builtLevel=~0u;builtKey=-1;bakedKey=~0u;hiddenRevision=~0u;builtPanes=~0u;
    researchCache.clear();researchLevel=~0u;
}
const std::vector<ResearchSector> &researchSectors() {return computeResearch();}
float researchClutterAmount() {return researchAmount();}
} // namespace doom3d
