/* [personal] Filth: bile and acid pools and trails, gore smears and drag
   trails, scaled by the hell-corruption gradient (sectorCorruption,
   sectorHellKind in corruption.cpp) so the late episodes get properly
   disgusting. Purely visual decals, placed deterministically from the map
   (FNV-1a over the map lumps, things read from the THINGS lump, integer
   hashing only); the artwork is generated per WAD from its own palette at
   one texel a unit (drag trails are stretched along their length to fit).
   - Bile pools: small irregular pools (at most 48 units) of muted ochre bile
     or dark olive acid with a black centre, a dried crust at the rim and an
     etched, darker halo with bubble dots; a few variants have one or two
     faintly glowing texels. Never bright green, never animated: they must
     never read as a damaging floor. In wall corners, at wall feet, on the
     lowest floor of a room (pits), at the foot of steps.
   - Bile trails: thin runs from a wall foot (it oozed down the wall) out to
     a small pool, or running over a floor to a step edge, its pool below.
   - Residue stains: dried, tide-ringed stains where a pool has been.
   Density: m = smoothstep(0.35, 0.9, corruption), more for the flesh kind.
   - Drag trails: long smeared drag marks with hand prints at the start,
     streaked, thinning and breaking up toward the end: from corpses (any
     episode) toward a passage out or a dark corner, and between monster
     start clusters in corrupted areas ("trails to the lair").
   - Claw streaks: three or four parallel dragged streaks.
   - Splatter clusters at wall feet, some with a low splash on the wall
     above (with drips run down to the floor).
   Gore scales with corruption and monster density; fresh (red) and dried
   (brown) variants. Never on doors, lifts, teleporters, moving sectors or
   liquids, 64 units from pickups and 128 from keys, clear of special and
   door walls. A crater (solid maps) hides what it reaches. Settings:
   bilePools, goreTrails, filthAmount (0-2); autoDetailDebug paints them in
   loud colours (pools orange, bile trails yellow, stains olive, drag trails
   cyan, claws blue, splatters green, wall splashes white). -filthlog lists
   each decal with a -renderview to look at it. */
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
    if(lump<0)return hash32((uint32_t)gameepisode*7919u+(uint32_t)gamemap*104729u+0xb11e9013u);
    uint32_t h=2166136261u;
    for(int part:{ML_THINGS,ML_LINEDEFS,ML_SIDEDEFS,ML_VERTEXES,ML_SECTORS}) {
        int length=W_LumpLength(lump+part);
        if(length>0)h=fnv(h,(const unsigned char*)W_CacheLumpNum(lump+part,PU_CACHE),(size_t)length);
    }
    return h^0xf117a5u;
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
float smooth(float a,float b,float x) {float t=std::clamp((x-a)/(b-a),0.0f,1.0f);return t*t*(3-2*t);}
bool isMonster(int type) {
    switch(type) {
    case 3004:case 9:case 65:case 3001:case 3002:case 58:case 3006:case 3005:case 3003:case 69:
    case 16:case 7:case 68:case 71:case 66:case 67:case 64:case 84:return true;
    default:return false;
    }
}
// Corpses and gore lying on the floor (decorations).
bool isCorpse(int type) {return type==10||type==12||type==15||(type>=18&&type<=22)||type==24||(type>=79&&type<=81);}

// ---------------------------------------------------------------------------
// Artwork, cached in images under keys clear of walls, lumps, blood, cards,
// ragdoll cards, infrastructure and acid.
constexpr int filthKeyBase=-0x5E800000;
enum {
    V_POOL=0,V_POOLS=6,      // 0-2 bile, 3-5 acid
    V_TRAIL=6,V_TRAILS=4,    // even bile, odd acid
    V_STAIN=10,V_STAINS=3,
    V_DRAG=13,V_DRAGS=6,     // 13-15 fresh, 16-18 dried
    V_CLAW=19,V_CLAWS=4,     // 19-20 fresh, 21-22 dried
    V_SPLAT=23,V_SPLATS=4,   // 23-24 fresh, 25-26 dried
    V_WALL=27,V_WALLS=4,     // 27-28 fresh, 29-30 dried
    V_COUNT=31
};
bool freshVariant(int v) {
    if(v>=V_DRAG&&v<V_CLAW)return v<V_DRAG+3;
    if(v>=V_CLAW&&v<V_SPLAT)return v<V_CLAW+2;
    if(v>=V_SPLAT&&v<V_WALL)return v<V_SPLAT+2;
    if(v>=V_WALL)return v<V_WALL+2;
    return false;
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
struct Blob { float x,y,r; };
// A metaball field with a noisy edge.
std::vector<char> blobField(int w,int h,const std::vector<Blob> &blobs,uint32_t seed,float rough=0.7f) {
    std::vector<char> inside((size_t)w*h,0);
    for(int y=1;y<h-1;++y)for(int x=1;x<w-1;++x) {
        float px=x+0.5f,py=y+0.5f,field=0;
        for(const Blob &b:blobs){float dx=px-b.x,dy=py-b.y;field+=b.r*b.r/std::max(0.5f,dx*dx+dy*dy);}
        float edge=1.0f+(valueNoise((float)x,(float)y,4,seed^1u)-0.5f)*rough+(hashUnit(x,y,seed^2u)-0.5f)*0.12f;
        inside[(size_t)y*w+x]=field>edge;
    }
    return inside;
}

// Bile: muted ochre and brown. Acid: dark olive with a black centre. Never
// the bright green of nukage.
struct Liquid { std::array<int,3> deep,mid,scum,wet,crust,crustDark,crustLight,etch,etchDark,bubble,glow; };
// (Picked from what the Doom palette has: olive greys for the liquid,
// ochre browns for the dried crust.)
const Liquid bileColors={{63,71,43},{83,87,59},{103,107,79},{123,127,99},{95,67,35},{63,47,23},{107,71,39},{51,43,19},{43,35,15},{91,99,71},{150,146,58}};
const Liquid acidColors={{14,16,8},{34,40,14},{50,58,22},{70,78,34},{70,68,36},{50,50,26},{86,82,44},{22,24,14},{12,14,8},{56,58,30},{112,136,42}};
byte col(const std::array<int,3> &c) {return rgb(c[0],c[1],c[2]);}

Canvas makePool(int v,uint32_t seed,bool acid) {
    const Liquid &L=acid?acidColors:bileColors;
    const int W=48,H=48;Canvas c(W,H);
    float cx=24,cy=24;
    std::vector<Blob> blobs={{cx,cy,8.5f+3.5f*hashUnit(v,1,seed)}};
    int lobes=3+int(hashUnit(v,2,seed)*3);
    for(int i=0;i<lobes;++i) {
        float a=hashUnit(i,3,seed)*2*doomPi,d=5+8*hashUnit(i,4,seed);
        blobs.push_back({cx+std::cos(a)*d,cy+std::sin(a)*d*0.8f,2.5f+4.5f*hashUnit(i,5,seed)});
    }
    auto inside=blobField(W,H,blobs,seed);
    // Keep the rim margin free for the etched halo.
    for(int y=0;y<H;++y)for(int x=0;x<W;++x)if(x<4||y<4||x>=W-4||y>=H-4)inside[(size_t)y*W+x]=0;
    auto depth=distanceTo(inside,W,H,true),reach=distanceTo(inside,W,H,false);
    for(int y=0;y<H;++y)for(int x=0;x<W;++x) {
        size_t i=(size_t)y*W+x;float h=hashUnit(x,y,seed^0x33u);
        if(!inside[i]) {
            int r=reach[i];
            if(r<=2&&h<0.5f-0.13f*r) c.put(x,y,h<0.14f?col(L.etchDark):col(L.etch));   // the etched rim, darker
            else if(r==3&&h<0.07f) c.put(x,y,col(L.bubble));                           // dried bubble dots
            continue;
        }
        int d=depth[i];float n=valueNoise((float)x,(float)y,5,seed^4u);
        bool glows=v%3==0;
        if(d==1) c.put(x,y,h<0.3f?col(L.crustLight):h<0.75f?col(L.crust):col(L.crustDark));
        else if(d==2) c.put(x,y,h<0.3f?col(L.wet):col(L.crustDark));                    // a lighter texel at the wet edge
        else if(glows&&d>=4&&h<0.004f) c.put(x,y,col(L.glow),150);
        else if(h<0.018f) c.put(x,y,col(L.bubble));                                       // a bubble
        else if(acid&&d>=6&&n<0.55f) c.put(x,y,h<0.6f?col(L.deep):rgb(22,26,10));         // the black centre
        else if(n>0.78f) c.put(x,y,col(L.scum));
        else c.put(x,y,n<0.4f?col(L.deep):col(L.mid));
    }
    // A short run or two out of the pool, ending in a bead.
    int runs=1+int(hashUnit(v,6,seed)*2);
    for(int k=0;k<runs;++k) {
        float a=hashUnit(k,7,seed)*2*doomPi,x=cx,y=cy,dx=std::cos(a),dy=std::sin(a);
        for(int s=0;s<30&&inside[(size_t)std::clamp((int)y,0,H-1)*W+std::clamp((int)x,0,W-1)];++s){x+=dx;y+=dy;}
        int run=3+int(hashUnit(k,8,seed)*7);
        for(int s=0;s<run;++s) {
            int ix=(int)x,iy=(int)y;
            if(ix<2||iy<2||ix>=W-2||iy>=H-2)break;
            c.put(ix,iy,s%3==0?col(L.crust):col(L.mid));
            x+=dx;y+=dy+(hashUnit(s,k,seed^7u)-0.5f)*0.6f;
        }
        c.put((int)x,(int)y,col(L.crust));c.put((int)x+1,(int)y,col(L.deep));
    }
    return c;
}
// A thin run along u: from a source at u=0 (a wall foot) to a little pool.
Canvas makeTrail(int v,uint32_t seed,bool acid) {
    const Liquid &L=acid?acidColors:bileColors;
    const int W=v<2?64:96,H=20;Canvas c(W,H);
    std::vector<char> wet((size_t)W*H,0);
    auto mark=[&](int x,int y){if(x>=1&&y>=1&&x<W-1&&y<H-1)wet[(size_t)y*W+x]=1;};
    // The source smear at the wall.
    for(int y=0;y<H;++y)for(int x=0;x<6;++x)
        if(std::hypot((x-1.0f)*1.2f,y-H*0.5f)<3.5f+hashUnit(x,y,seed^9u)*1.5f)mark(x,y);
    // The run, meandering, one or two texels wide, widening in places.
    float y=H*0.5f,dir=0;
    int end=W-26+int(hashUnit(v,1,seed)*10);
    for(int x=2;x<end;++x) {
        dir+=(hashUnit(x,2,seed)-0.5f)*0.35f;dir*=0.9f;y=std::clamp(y+dir,4.0f,H-5.0f);
        float wide=valueNoise((float)x,0,9,seed^3u);
        mark(x,(int)y);
        if(wide>0.25f)mark(x,(int)y+1);
        if(wide>0.65f){mark(x,(int)y-1);mark(x,(int)y+2);}
    }
    // The pool it ends in.
    float px=(float)end+4,py=y;
    for(int yy=0;yy<H;++yy)for(int xx=end-6;xx<W;++xx) {
        float r=std::hypot((xx+0.5f-px)*0.8f,yy+0.5f-py)+(valueNoise((float)xx,(float)yy,3,seed^5u)-0.5f)*3;
        if(r<6.5f+1.5f*hashUnit(v,4,seed))mark(xx,yy);
    }
    auto depth=distanceTo(wet,W,H,true),reach=distanceTo(wet,W,H,false);
    for(int yy=0;yy<H;++yy)for(int xx=0;xx<W;++xx) {
        size_t i=(size_t)yy*W+xx;float h=hashUnit(xx,yy,seed^6u);
        if(!wet[i]) {
            if(reach[i]==1&&h<0.32f)c.put(xx,yy,col(L.etch));       // residue along the run
            else if(reach[i]==2&&h<0.06f)c.put(xx,yy,col(L.etchDark));
            continue;
        }
        int d=depth[i];
        if(d==1&&xx>end-6) c.put(xx,yy,h<0.5f?col(L.crust):col(L.crustLight));
        else if(d==1) c.put(xx,yy,h<0.2f?col(L.wet):h<0.6f?col(L.mid):col(L.crust));
        else if(h<0.03f) c.put(xx,yy,col(L.wet));
        else c.put(xx,yy,acid&&d>=3?col(L.deep):h<0.5f?col(L.mid):col(L.deep));
    }
    if(v%2==0)c.put(end+3,(int)py,col(L.glow),120);
    return c;
}
// A dried residue stain: tide rings, the floor showing through.
Canvas makeStain(int v,uint32_t seed) {
    const int W=36,H=36;Canvas c(W,H);
    std::vector<Blob> blobs={{18,18,9.0f+3*hashUnit(v,1,seed)}};
    for(int i=0;i<3;++i){float a=hashUnit(i,2,seed)*2*doomPi;blobs.push_back({18+std::cos(a)*7,18+std::sin(a)*7,3+3*hashUnit(i,3,seed)});}
    auto inside=blobField(W,H,blobs,seed,0.9f);
    for(int y=0;y<H;++y)for(int x=0;x<W;++x)if(x<2||y<2||x>=W-2||y>=H-2)inside[(size_t)y*W+x]=0;
    auto depth=distanceTo(inside,W,H,true);
    for(int y=0;y<H;++y)for(int x=0;x<W;++x) {
        size_t i=(size_t)y*W+x;if(!inside[i])continue;
        int d=depth[i];float h=hashUnit(x,y,seed^3u),n=valueNoise((float)x,(float)y,4,seed^4u);
        if(d==1) c.put(x,y,h<0.4f?rgb(66,56,30):rgb(52,44,24));                      // the outer tide line
        else if(d==4&&h<0.7f) c.put(x,y,rgb(58,50,28));                              // an inner one
        else if(n<0.38f||h<0.25f) continue;                                          // the floor shows through
        else c.put(x,y,n<0.6f?rgb(48,42,26):rgb(40,36,22));
    }
    return c;
}

// Gore colours: fresh red or dried brown.
struct Gore { std::array<int,3> black,deep,mid,bright,shine; };
const Gore freshGore={{48,0,0},{80,4,4},{104,8,6},{128,16,12},{160,36,28}};
const Gore driedGore={{36,12,8},{58,18,12},{76,26,16},{94,36,22},{110,48,30}};
// A drag mark along u: a heavy blot at u=0 with hand prints, streaked,
// thinning and breaking up toward the end.
Canvas makeDrag(int v,uint32_t seed,bool fresh) {
    const Gore &G=fresh?freshGore:driedGore;
    const int W=128,H=32;Canvas c(W,H);
    std::vector<char> in((size_t)W*H,0);
    const float mid=H*0.5f;
    std::vector<Blob> blot={{10,mid,9.5f},{18,mid-5,6},{17,mid+5,6}};
    auto start=blobField(W,H,blot,seed^0x77u);
    for(int y=0;y<H;++y)for(int x=0;x<26;++x)if(start[(size_t)y*W+x])in[(size_t)y*W+x]=1;
    float bend=(hashUnit(v,1,seed)-0.5f)*6,w0=9.0f+2.5f*hashUnit(v,2,seed);
    std::vector<float> centre(W),halfWidth(W);
    for(int x=0;x<W;++x) {
        float t=x/(float)W;
        centre[x]=mid+bend*std::sin(t*doomPi)+(valueNoise((float)x,0,19,seed^2u)-0.5f)*5;
        halfWidth[x]=w0*(1.0f-0.55f*t)*(0.6f+0.7f*valueNoise((float)x,1,11,seed^3u));
    }
    for(int x=14;x<W-2;++x) {
        float t=(x-14)/(float)(W-16);
        for(int y=1;y<H-1;++y) {
            float off=std::abs(y+0.5f-centre[x]);
            if(off>halfWidth[x]+(hashUnit(x,y,seed^4u)-0.5f)*1.6f)continue;
            // Streaks along the drag break up toward the end, and it
            // skips where the body was lifted.
            float streak=valueNoise((float)x,(float)y*4,7,seed^5u);
            if(streak<0.08f+0.75f*std::pow(t,1.4f))continue;
            if(valueNoise((float)x,0,9,seed^11u)<0.55f*t-0.1f)continue;
            in[(size_t)y*W+x]=1;
        }
    }
    auto depth=distanceTo(in,W,H,true);
    for(int y=0;y<H;++y)for(int x=0;x<W;++x) {
        size_t i=(size_t)y*W+x;if(!in[i])continue;
        float h=hashUnit(x,y,seed^6u),tone=valueNoise((float)x,(float)y*3,6,seed^7u),t=x/(float)W;
        int d=depth[i];
        if(d==1&&h<0.6f) c.put(x,y,col(G.black));                                    // dried, darker edge
        else if(fresh&&h<0.012f&&t<0.5f) c.put(x,y,col(G.shine));
        else if(tone<0.35f) c.put(x,y,h<0.2f?col(G.black):col(G.deep));              // streaks: darker and lighter, wandering
        else if(tone>0.82f&&t>0.1f) c.put(x,y,col(G.bright));
        else c.put(x,y,h<0.55f?col(G.mid):col(G.deep));
    }
    // Hand prints near the start, where it was grabbed and dragged.
    int prints=1+int(hashUnit(v,8,seed)*2);
    for(int k=0;k<prints;++k) {
        int px=5+int(hashUnit(k,9,seed)*16),py=(k%2?int(mid)+10:int(mid)-11)+int((hashUnit(k,10,seed)-0.5f)*3);
        for(int y=-2;y<=2;++y)for(int x=-2;x<=2;++x)if(x*x*0.8f+y*y*0.6f<3.5f)c.put(px+x,py+y,col(G.deep));
        for(int f=0;f<4;++f)for(int s=1;s<=3;++s)c.put(px-2-s,py-2+f+(f>1?1:0)-0,s==3?col(G.mid):col(G.deep)); // fingers toward the body
        c.put(px,py+(k%2?-3:3),col(G.deep));                                         // the thumb
    }
    // Specks past the end.
    for(int k=0;k<10;++k) {
        int x=W-24+int(hashUnit(k,11,seed)*22),y=(int)(mid+(hashUnit(k,12,seed)-0.5f)*10);
        if(hashUnit(k,13,seed)<0.7f)c.put(x,y,col(G.deep));
    }
    return c;
}
// Claw streaks: parallel dragged lines, a pressed blot where they start.
Canvas makeClaw(int v,uint32_t seed,bool fresh) {
    const Gore &G=fresh?freshGore:driedGore;
    const int W=72,H=20;Canvas c(W,H);
    int count=3+int(hashUnit(v,1,seed)*2);
    float wave=(hashUnit(v,2,seed)-0.5f)*0.12f;
    for(int k=0;k<count;++k) {
        float y=4+k*(12.0f/(count-1))+(hashUnit(k,3,seed)-0.5f)*1.5f;
        int length=40+int(hashUnit(k,4,seed)*28),startX=2+int(hashUnit(k,5,seed)*5);
        for(int x=startX;x<std::min(W-1,startX+length);++x) {
            float t=(x-startX)/(float)length;
            y+=wave+(hashUnit(x,k,seed^6u)-0.5f)*0.25f;
            if(t>0.6f&&hashUnit(x,k,seed^7u)<(t-0.6f)*2.2f)continue;
            int iy=(int)y;
            c.put(x,iy,t<0.15f?col(G.deep):hashUnit(x,iy,seed^8u)<0.3f?col(G.bright):col(G.mid));
            if(t<0.35f&&hashUnit(x,iy,seed^9u)<0.7f)c.put(x,iy+1,col(G.black));
        }
        for(int yy=-1;yy<=1;++yy)for(int xx=-1;xx<=1;++xx)if(hashUnit(xx+k,yy,seed^10u)<0.75f)c.put(startX+xx,(int)(4+k*(12.0f/(count-1)))+yy,col(G.deep));
    }
    return c;
}
// A splatter cluster at a wall foot: the wall along v=0, flung outward.
Canvas makeSplat(int v,uint32_t seed,bool fresh) {
    const Gore &G=fresh?freshGore:driedGore;
    const int W=44,H=36;Canvas c(W,H);
    std::vector<Blob> blobs={{22,3,7.5f+3*hashUnit(v,1,seed)},{16+12*hashUnit(v,2,seed),8,3.5f}};
    auto in=blobField(W,H,blobs,seed,0.9f);
    for(int x=0;x<W;++x)if(std::abs(x-22)<14&&hashUnit(x,0,seed^4u)<0.8f)in[(size_t)1*W+x]=1;
    auto depth=distanceTo(in,W,H,true);
    for(int y=0;y<H;++y)for(int x=0;x<W;++x) {
        size_t i=(size_t)y*W+x;if(!in[i])continue;
        float h=hashUnit(x,y,seed^3u);
        c.put(x,y,depth[i]==1?(h<0.5f?col(G.black):col(G.deep)):h<0.02f&&fresh?col(G.shine):h<0.5f?col(G.mid):col(G.deep));
    }
    int drops=14+int(hashUnit(v,5,seed)*10);
    for(int k=0;k<drops;++k) {
        float a=doomPi*0.5f+(hashUnit(k,6,seed)-0.5f)*doomPi*0.95f,d=7+24*hashUnit(k,7,seed)*hashUnit(k,8,seed)+4;
        float px=22+std::cos(a)*d,py=2+std::sin(a)*d,r=std::max(0.5f,2.4f-d*0.07f)*(0.6f+0.6f*hashUnit(k,9,seed));
        bool streak=hashUnit(k,10,seed)<0.3f;
        for(int s=0;s<(streak?4:1);++s) {
            float qx=px+std::cos(a)*s*1.5f,qy=py+std::sin(a)*s*1.5f,rr=r*(1-s*0.2f);
            for(int y=(int)(qy-rr)-1;y<=(int)(qy+rr)+1;++y)for(int x=(int)(qx-rr)-1;x<=(int)(qx+rr)+1;++x)
                if(std::hypot(x+0.5f-qx,y+0.5f-qy)<=std::max(0.6f,rr))c.put(x,y,hashUnit(x,y,seed^11u)<0.4f?col(G.deep):col(G.mid));
        }
    }
    return c;
}
// A low splash on a wall: the floor at the bottom row, drips run down.
Canvas makeWallSplash(int v,uint32_t seed,bool fresh) {
    const Gore &G=fresh?freshGore:driedGore;
    const int W=32,H=40;Canvas c(W,H);
    float cy=H-14-10*hashUnit(v,1,seed),cx=16+(hashUnit(v,2,seed)-0.5f)*6;
    std::vector<Blob> blobs={{cx,cy,4.5f+2.5f*hashUnit(v,3,seed)},{cx+(hashUnit(v,4,seed)-0.5f)*8,cy-3,2.5f}};
    auto in=blobField(W,H,blobs,seed,0.9f);
    // The foot: a smeared band where it met the floor.
    for(int y=H-4;y<H;++y)for(int x=3;x<W-3;++x)if(valueNoise((float)x,(float)y,4,seed^5u)>0.35f+0.12f*(H-1-y))in[(size_t)y*W+x]=1;
    auto depth=distanceTo(in,W,H,true);
    for(int y=0;y<H;++y)for(int x=0;x<W;++x) {
        size_t i=(size_t)y*W+x;if(!in[i])continue;
        float h=hashUnit(x,y,seed^6u);
        c.put(x,y,depth[i]==1?(h<0.5f?col(G.black):col(G.deep)):h<0.5f?col(G.mid):col(G.deep));
    }
    int drops=6+int(hashUnit(v,7,seed)*8);
    for(int k=0;k<drops;++k) {
        float a=-doomPi*0.5f+(hashUnit(k,8,seed)-0.5f)*doomPi*1.4f,d=6+10*hashUnit(k,9,seed);
        c.put((int)(cx+std::cos(a)*d),(int)(cy+std::sin(a)*d),hashUnit(k,10,seed)<0.5f?col(G.deep):col(G.mid));
    }
    int drips=1+int(hashUnit(v,11,seed)*3);
    for(int k=0;k<drips;++k) {
        int x=(int)(cx+(hashUnit(k,12,seed)-0.5f)*8),y0=(int)cy+3;
        int len=int((H-y0)*(0.5f+0.5f*hashUnit(k,13,seed)));
        for(int y=y0;y<y0+len&&y<H;++y)c.put(x,y,col(G.deep));
        c.put(x,std::min(H-1,y0+len),col(G.black));c.put(x+1,std::min(H-1,y0+len),col(G.deep));
    }
    return c;
}
std::array<int,3> debugColor(int v) {
    if(v<V_TRAIL)return {255,128,0};
    if(v<V_STAIN)return {255,255,0};
    if(v<V_DRAG)return {128,128,0};
    if(v<V_CLAW)return {0,255,255};
    if(v<V_SPLAT)return {0,64,255};
    if(v<V_WALL)return {0,255,0};
    return {255,255,255};
}
Image &filthImage(int variant,bool debug) {
    int key=filthKeyBase+variant+(debug?256:0);
    auto found=images.find(key);if(found!=images.end())return found->second;
    uint32_t seed=hash32((uint32_t)variant*0x9e3779b9u+0xf1175eedu);
    bool fresh=freshVariant(variant);
    Canvas c=variant<V_TRAIL?makePool(variant,seed,variant>=V_POOL+3):
             variant<V_STAIN?makeTrail(variant-V_TRAIL,seed,(variant-V_TRAIL)%2==1):
             variant<V_DRAG?makeStain(variant-V_STAIN,seed):
             variant<V_CLAW?makeDrag(variant-V_DRAG,seed,fresh):
             variant<V_SPLAT?makeClaw(variant-V_CLAW,seed,fresh):
             variant<V_WALL?makeSplat(variant-V_SPLAT,seed,fresh):makeWallSplash(variant-V_WALL,seed,fresh);
    if(debug) {
        auto loud=debugColor(variant);byte index=paletteIndex(loud[0],loud[1],loud[2]);
        for(size_t i=0;i+1<c.px.size();i+=2)if(c.px[i+1])c.px[i]=index;
        std::fill(c.mask.begin(),c.mask.end(),0);
    }
    bool glowing=std::any_of(c.mask.begin(),c.mask.end(),[](byte m){return m!=0;});
    return images.emplace(key,upload(c.w,c.h,c.px.data(),0,0,glowing?c.mask.data():nullptr)).first->second;
}

// ---------------------------------------------------------------------------
// This level's filth.
enum Kind { K_POOL,K_TRAIL,K_STAIN,K_DRAG,K_CLAW,K_SPLAT,K_WALL,K_KINDS };
const char *kindName[K_KINDS]={"bile pool","bile trail","residue stain","drag trail","claw streaks","splatter","wall splash"};
struct Decal {
    int variant=0,sector=0,kind=0;bool hidden=false,wall=false;
    float x=0,y=0,z=0,reach=0,nx=0,ny=0,wet=0,angle=0,halfU=0;size_t first=0,count=0;
    std::vector<std::array<float,3>> checks;
};
std::vector<Decal> decals;
std::vector<Vertex> staticVertices;
std::vector<int> leafSector;
unsigned builtLevel=~0u;int builtKey=-1;unsigned hiddenRevision=~0u;
int counts[K_KINDS]={};

int settingsKey() {
    if(!settings.bilePools&&!settings.goreTrails)return 0;
    return 1+(settings.bilePools?1:0)+(settings.goreTrails?2:0)+4*(int)std::lround(std::clamp(settings.filthAmount,0.0f,2.0f)*100);
}
// A rotated rectangle on a sector's floor, clipped to the floor polygons of
// its sector and of the neighbours that accept it (still, at the same
// height). halfU/halfV are world half sizes; the image is stretched to fit.
void flatDecal(Decal &decal,float cx,float cy,float halfU,float halfV,float angle,bool flip,const Image &image,
               const std::function<bool(int,float)> &accept) {
    const sector_t &home=sectors[decal.sector];
    float c=std::cos(angle),s=std::sin(angle),reach=std::hypot(halfU,halfV);
    float su=image.width/(2*halfU),sv=image.height/(2*halfV);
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
            float u=((p.x-cx)*across.x+(p.y-cy)*across.y+halfU)*su,v=(halfV-((p.x-cx)*up.x+(p.y-cy)*up.y))*sv;
            if(flip)v=image.height-v;
            Vertex out{};out.x=p.x;out.y=p.y;out.z=z;out.u=u;out.v=v;out.mode=MODE_BLOOD|sectorMode(&sector);
            return out;
        };
        for(size_t n=1;n+1<polygon.size();++n)
            for(Point p:{polygon[0],polygon[n],polygon[n+1]})staticVertices.push_back(vertex(p));
    }
    decal.count=staticVertices.size()-decal.first;
    decal.x=cx;decal.y=cy;decal.z=z;decal.reach=reach;decal.angle=angle;decal.halfU=halfU;
    // Crater checks: the centre and both ends along its length.
    for(float k:{0.0f,-0.8f,0.8f}) {
        float x=cx+across.x*halfU*k,y=cy+across.y*halfU*k;
        decal.checks.push_back({x,y,z-1});decal.checks.push_back({x,y,z+1});
    }
}

struct Wall { Point a,b;int sector,line,side,section; };
struct Spot { Point p,n;int wall;float along,len,endDistance; };

void build() {
    auto started=std::chrono::steady_clock::now();
    decals.clear();staticVertices.clear();
    for(int &c:counts)c=0;
    leafSector.assign(floors.size(),-1);
    for(int s=0;s<numsectors;++s)for(int leaf:sectorFloors[s])if(leaf>=0&&leaf<(int)leafSector.size())leafSector[leaf]=s;
    hiddenRevision=~0u;
    float amount=std::clamp(settings.filthAmount,0.0f,2.0f);
    if(settingsKey()==0||amount<=0||numsectors<=0)return;
    const bool debug=settings.autoDetailDebug!=0;(void)debug;
    int lump=mapLump();
    uint32_t seed=mapHash(lump);
    auto things=mapThings(lump);
    int skillBit=gameskill<=sk_easy?1:gameskill==sk_medium?2:4;
    struct Clear { float x,y,radius; };
    std::vector<Clear> clear;
    std::vector<Point> monsters,corpses;
    for(const MapThing &t:things) {
        if(t.flags&16)continue;
        float radius=0;
        if(t.type==5||t.type==6||t.type==13||t.type==38||t.type==39||t.type==40)radius=128;                     // keys
        else if((t.type>=2001&&t.type<=2026)||(t.type>=2045&&t.type<=2049)||t.type==8||t.type==17||t.type==83)radius=64; // pickups
        else if(t.type==11||t.type==14)radius=64;                                                                 // deathmatch starts, teleport exits
        else if(t.type>=1&&t.type<=4)radius=32;                                                                   // player starts
        if(radius>0)clear.push_back({(float)t.x,(float)t.y,radius});
        if(!(t.flags&skillBit))continue;
        if(isMonster(t.type))monsters.push_back({(float)t.x,(float)t.y});
        else if(isCorpse(t.type))corpses.push_back({(float)t.x,(float)t.y});
    }
    auto clearOf=[&](float x,float y,float share) {
        for(const Clear &c:clear)if(std::hypot(c.x-x,c.y-y)<c.radius*share)return false;
        return true;
    };
    // Sectors that may move (as acid.cpp tells them), teleporter pads.
    std::vector<char> moving(numsectors,0);
    std::unordered_set<int> activeTags;
    for(int i=0;i<numlines;++i)if(lines[i].special&&lines[i].tag)activeTags.insert(lines[i].tag);
    for(int i=0;i<numsectors;++i)
        if((sectors[i].tag&&activeTags.count(sectors[i].tag))||sectors[i].special==10||sectors[i].special==14)moving[i]=1;
    for(int i=0;i<numlines;++i) {
        int special=lines[i].special;
        bool manual=special==1||special==26||special==27||special==28||(special>=31&&special<=34)||special==117||special==118;
        if(manual&&lines[i].backsector)moving[lines[i].backsector-sectors]=1;
        bool teleport=special==39||special==97||special==125||special==126;
        if(teleport)for(const sector_t *s:{lines[i].frontsector,lines[i].backsector})if(s)moving[s-sectors]=1;
    }
    auto liquid=[&](int s){return ((size_t)s<sectorMist.size()&&sectorMist[s].liquid)||Game_DamagingFloor(sectors[s].special)||sectors[s].floorpic==skyflatnum;};
    auto usable=[&](int s){return s>=0&&s<numsectors&&!moving[s]&&!liquid(s)&&ceilZ(&sectors[s])-floorZ(&sectors[s])>=40;};
    auto floorAccepts=[&](int s,float z){return usable(s)&&std::abs(floorZ(&sectors[s])-z)<0.5f;};
    // Walls (what pools gather at), guarded walls (specials, doors, lifts,
    // teleporters beside) keep everything away.
    std::vector<Wall> walls;std::vector<std::pair<Point,Point>> guarded;
    struct Step { Point a,b;int high,low; };
    std::vector<Step> steps;
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        Point a={units(line.v1->x),units(line.v1->y)},b={units(line.v2->x),units(line.v2->y)};
        const sector_t *front=line.frontsector,*back=line.backsector;
        bool guard=line.special!=0||(front&&moving[front-sectors])||(back&&moving[back-sectors]);
        if(guard){guarded.push_back({a,b});continue;}
        for(int side=0;side<2;++side) {
            const sector_t *own=side?back:front;
            if(!own)continue;
            const sector_t *other=side?front:back;
            int section=-1;
            if(!other)section=0;
            else if(floorZ(other)>=floorZ(own)+24)section=2;
            else if(ceilZ(other)<=floorZ(own)+24)section=-2; // closed above: a wall, but no low splash
            if(section!=-1)walls.push_back({side?b:a,side?a:b,int(own-sectors),i,side,section});
        }
        if(front&&back) {
            float df=floorZ(front),db=floorZ(back);
            if(std::abs(df-db)>=4&&std::abs(df-db)<=24)steps.push_back({a,b,int((df>db?front:back)-sectors),int((df>db?back:front)-sectors)});
        }
    }
    auto guardDistance=[&](Point p) {
        float best=1e9f;
        for(const auto &g:guarded)best=std::min(best,segmentDistance(p,g.first,g.second));
        return best;
    };
    // Low sectors (pits): lower than every neighbour.
    std::vector<char> pit(numsectors,1),hasNeighbour(numsectors,0);
    for(int i=0;i<numlines;++i) {
        const line_t &l=lines[i];if(!l.frontsector||!l.backsector)continue;
        int f=int(l.frontsector-sectors),b=int(l.backsector-sectors);
        hasNeighbour[f]=hasNeighbour[b]=1;
        if(floorZ(l.frontsector)>=floorZ(l.backsector))pit[f]=0;
        if(floorZ(l.backsector)>=floorZ(l.frontsector))pit[b]=0;
    }
    for(int s=0;s<numsectors;++s)if(!hasNeighbour[s])pit[s]=0;
    auto monstersNear=[&](Point p,float radius) {
        int n=0;for(Point m:monsters)if(std::hypot(m.x-p.x,m.y-p.y)<radius)++n;
        return n;
    };
    auto corpseNear=[&](Point p,float radius) {
        for(Point m:corpses)if(std::hypot(m.x-p.x,m.y-p.y)<radius)return true;
        return false;
    };
    // Placed filth: circles that keep decals apart.
    struct Circle { Point p;float r; };
    std::vector<Circle> taken;
    auto apart=[&](Point p,float r,float share=0.6f) {
        for(const Circle &c:taken)if(std::hypot(c.p.x-p.x,c.p.y-p.y)<(c.r+r)*share)return false;
        return true;
    };
    // Is the straight floor path a..b open (same floor height, no walls,
    // nothing guarded)? Returns how far it gets.
    auto openRun=[&](Point a,Point b,int sector,float minGuard) {
        float dx=b.x-a.x,dy=b.y-a.y,len=std::hypot(dx,dy);
        if(len<1)return 0.0f;
        dx/=len;dy/=len;
        float z=floorZ(&sectors[sector]),got=0;
        WallHit hit;
        if(firstSolidWall(a.x,a.y,z+12,dx,dy,0,len,hit))len=std::min(len,hit.t-6);
        for(float t=8;t<=len;t+=8) {
            Point q={a.x+dx*t,a.y+dy*t};
            int s=sectorOf(q.x,q.y);
            if(s!=sector&&!floorAccepts(s,z))break;
            if(guardDistance(q)<minGuard||(t>20&&!clearOf(q.x,q.y,1)))break;
            got=t;
        }
        return got;
    };
    int fleshSectors=0;float corruptionSum=0;
    for(int s=0;s<numsectors;++s){corruptionSum+=sectorCorruption(s);fleshSectors+=sectorHellKind(s);}
    // Spots along walls, every 40-56 units.
    std::vector<Spot> spots;
    for(int w=0;w<(int)walls.size();++w) {
        const Wall &wall=walls[w];
        if(!usable(wall.sector))continue;
        float ex=wall.b.x-wall.a.x,ey=wall.b.y-wall.a.y,len=std::hypot(ex,ey);
        if(len<20)continue;
        float tx=ex/len,ty=ey/len;
        float step=40+16*unit(seed,(uint32_t)w,1);
        for(float along=std::min(len*0.5f,10+step*unit(seed,(uint32_t)w,2));along<len-6;along+=step)
            spots.push_back({{wall.a.x+tx*along,wall.a.y+ty*along},{ty,-tx},w,along,len,std::min(along,len-along)});
    }
    // Open floor spots: centres of the larger floor pieces, 96 apart, at
    // least 40 from any wall.
    struct FloorSpot { Point p;int sector; };
    std::vector<FloorSpot> floorSpots;
    for(int leaf=0;leaf<(int)floors.size()&&leaf<(int)leafSector.size();++leaf) {
        int sec=leafSector[leaf];
        const auto &poly=floors[leaf];
        if(sec<0||!usable(sec)||poly.size()<3)continue;
        float area=0,cx=0,cy=0;
        for(size_t n=0;n<poly.size();++n) {
            const Point &a=poly[n],&b=poly[(n+1)%poly.size()];
            float cross=a.x*b.y-b.x*a.y;area+=cross;cx+=(a.x+b.x)*cross;cy+=(a.y+b.y)*cross;
        }
        if(std::abs(area)<2*48*48)continue;
        Point c={cx/(3*area),cy/(3*area)};
        if(sectorOf(c.x,c.y)!=sec)continue;
        bool near=false;
        for(const FloorSpot &f:floorSpots)if(std::hypot(f.p.x-c.x,f.p.y-c.y)<96){near=true;break;}
        for(const Wall &w:walls)if(!near&&segmentDistance(c,w.a,w.b)<40)near=true;
        if(!near)floorSpots.push_back({c,sec});
    }
    // Trails come in two lengths of artwork (64, 96): fit a run to one.
    auto trailFit=[](float got){return got>=88?std::min(got,96.0f):got>=56?std::min(got,72.0f):0.0f;};
    auto place=[&](int kind,int variant,int sector,float cx,float cy,float halfU,float halfV,float angle,bool flip,float wet) {
        const Image &image=filthImage(variant,false);
        Decal decal;decal.variant=variant;decal.sector=sector;decal.kind=kind;decal.wet=wet;
        flatDecal(decal,cx,cy,halfU,halfV,angle,flip,image,floorAccepts);
        if(!decal.count)return false;
        decals.push_back(std::move(decal));++counts[kind];
        return true;
    };

    // --- Bile: pools, trails from walls, stains ---------------------------
    if(settings.bilePools) {
        // In hashed order, so the cap thins the whole map evenly.
        std::vector<std::pair<uint32_t,size_t>> order;
        for(size_t k=0;k<spots.size();++k)order.push_back({hash32(seed^(uint32_t)k*0x85ebca6bu),k});
        std::sort(order.begin(),order.end());
        int bileCap=(int)std::lround(100*amount),bile=0;
        for(const auto &entry:order) {
            if(bile>=bileCap)break;
            size_t k=entry.second;
            const Spot &spot=spots[k];const Wall &wall=walls[spot.wall];
            int s=wall.sector;
            float C=sectorCorruption(s),m=smooth(0.35f,0.9f,C);
            if(m<=0)continue;
            uint32_t own=hash32(seed^(uint32_t)k*0x27d4eb2fu^0xb11eu);
            float chance=0.2f*m*(sectorHellKind(s)?1.5f:1.0f)*(pit[s]?1.7f:1.0f)*(spot.endDistance<40?1.4f:1.0f)*amount;
            if(unit(own,1)>=std::min(0.85f,chance))continue;
            float pick=unit(own,2);bool acid=unit(own,3)<(sectorHellKind(s)?0.3f:0.5f);
            Point p=spot.p,n=spot.n;
            if(pick<0.45f) {                    // a pool in the corner or at the wall foot
                int variant=V_POOL+(acid?3:0)+int(hash32(own^0x51u)%3);
                float r=20+4*unit(own,4),scale=0.8f+0.2f*unit(own,5);
                Point c={p.x+n.x*(r*scale-4),p.y+n.y*(r*scale-4)};
                if(spot.endDistance<40){float tx=-n.y,ty=n.x,toward=spot.along<spot.len*0.5f?-1.0f:1.0f;float slide=std::max(0.0f,spot.endDistance-r*scale*0.8f)*toward;c.x+=tx*slide;c.y+=ty*slide;}
                if(sectorOf(c.x,c.y)!=s||guardDistance(c)<std::max(24.0f,r*scale)||!clearOf(c.x,c.y,1)||!apart(c,r*scale))continue;
                if(place(K_POOL,variant,s,c.x,c.y,24*scale,24*scale,unit(own,6)*2*doomPi,unit(own,7)<0.5f,0.45f)){taken.push_back({c,r*scale});++bile;}
            } else if(pick<0.8f) {              // a run from the wall foot out to a little pool
                float angle=std::atan2(n.y,n.x)+(unit(own,8)-0.5f)*0.9f;
                float length=trailFit(openRun(p,{p.x+std::cos(angle)*96,p.y+std::sin(angle)*96},s,20));
                if(length<56)continue;
                int variant=V_TRAIL+(acid?1:0)+(length>80?2:0);
                float half=length*0.5f;
                Point c={p.x+std::cos(angle)*half,p.y+std::sin(angle)*half},tip={p.x+std::cos(angle)*length,p.y+std::sin(angle)*length};
                if(guardDistance(c)<24||!clearOf(c.x,c.y,1)||!clearOf(tip.x,tip.y,1)||!apart(c,half*0.8f)||!apart(tip,12))continue;
                if(place(K_TRAIL,variant,s,c.x,c.y,half,10,angle,unit(own,9)<0.5f,0.35f)){taken.push_back({c,half*0.7f});taken.push_back({tip,10});++bile;}
            } else {                             // a dried stain where a pool was
                int variant=V_STAIN+int(hash32(own^0x53u)%V_STAINS);
                Point c={p.x+n.x*(14+10*unit(own,10)),p.y+n.y*(14+10*unit(own,10))};
                if(sectorOf(c.x,c.y)!=s||guardDistance(c)<24||!clearOf(c.x,c.y,1)||!apart(c,16))continue;
                if(place(K_STAIN,variant,s,c.x,c.y,18,18,unit(own,11)*2*doomPi,false,0)){taken.push_back({c,16});++bile;}
            }
        }
        // Runs to step edges, a small pool below.
        for(size_t k=0;k<steps.size();++k) {
            const Step &st=steps[k];
            if(!usable(st.high)||!usable(st.low))continue;
            float C=sectorCorruption(st.high),m=smooth(0.35f,0.9f,C);
            uint32_t own=hash32(seed^(uint32_t)k*0x165667b1u^0xd4a1u);
            if(m<=0||unit(own,1)>=std::min(0.6f,0.14f*m*(sectorHellKind(st.high)?1.5f:1.0f)*amount))continue;
            float ex=st.b.x-st.a.x,ey=st.b.y-st.a.y,len=std::hypot(ex,ey);
            if(len<48)continue;
            float t=0.25f+0.5f*unit(own,2);
            Point e={st.a.x+ex*t,st.a.y+ey*t},n={ey/len,-ex/len};
            // n toward the high side.
            if(sectorOf(e.x+n.x*4,e.y+n.y*4)!=st.high){n.x=-n.x;n.y=-n.y;}
            if(sectorOf(e.x+n.x*4,e.y+n.y*4)!=st.high||sectorOf(e.x-n.x*4,e.y-n.y*4)!=st.low)continue;
            float angle=std::atan2(-n.y,-n.x)+(unit(own,3)-0.5f)*0.6f; // running toward the edge
            float length=trailFit(openRun({e.x+n.x*2,e.y+n.y*2},{e.x-std::cos(angle)*96+n.x*2,e.y-std::sin(angle)*96+n.y*2},st.high,20));
            if(length<56)continue;
            Point start={e.x+n.x*2-std::cos(angle)*length,e.y+n.y*2-std::sin(angle)*length},c={(start.x+e.x)*0.5f,(start.y+e.y)*0.5f};
            bool acid=unit(own,4)<0.4f;
            if(guardDistance(c)<24||guardDistance(e)<24||!clearOf(c.x,c.y,1)||!clearOf(e.x,e.y,1)||!apart(c,length*0.4f))continue;
            if(!place(K_TRAIL,V_TRAIL+(acid?1:0)+(length>80?2:0),st.high,c.x,c.y,length*0.5f,10,angle,unit(own,5)<0.5f,0.35f))continue;
            taken.push_back({c,length*0.35f});
            Point below={e.x-n.x*16,e.y-n.y*16};
            if(sectorOf(below.x,below.y)==st.low&&guardDistance(below)>=24&&clearOf(below.x,below.y,1)&&apart(below,14))
                if(place(K_POOL,V_POOL+(acid?3:0)+int((own>>8)%3),st.low,below.x,below.y,18,18,unit(own,6)*2*doomPi,false,0.45f))taken.push_back({below,14});
        }
    }

    // Pools out on the open floor too, more on a room's lowest floor.
    if(settings.bilePools) {
        for(size_t k=0;k<floorSpots.size();++k) {
            const FloorSpot &f=floorSpots[k];
            float m=smooth(0.35f,0.9f,sectorCorruption(f.sector));
            uint32_t own=hash32(seed^(uint32_t)k*0x68e31da4u^0xf100u);
            if(m<=0||unit(own,1)>=std::min(0.8f,0.18f*m*(sectorHellKind(f.sector)?1.5f:1.0f)*(pit[f.sector]?2.0f:1.0f)*amount))continue;
            Point c={f.p.x+(unit(own,2)-0.5f)*24,f.p.y+(unit(own,3)-0.5f)*24};
            if(sectorOf(c.x,c.y)!=f.sector||guardDistance(c)<32||!clearOf(c.x,c.y,1)||!apart(c,22))continue;
            if(unit(own,4)<0.25f) {
                if(place(K_STAIN,V_STAIN+int(hash32(own^0x54u)%V_STAINS),f.sector,c.x,c.y,18,18,unit(own,5)*2*doomPi,false,0))taken.push_back({c,16});
                continue;
            }
            bool acid=unit(own,6)<(sectorHellKind(f.sector)?0.3f:0.5f);
            float scale=0.8f+0.2f*unit(own,7);
            if(place(K_POOL,V_POOL+(acid?3:0)+int(hash32(own^0x55u)%3),f.sector,c.x,c.y,24*scale,24*scale,unit(own,8)*2*doomPi,unit(own,9)<0.5f,0.45f))
                taken.push_back({c,20*scale});
        }
    }

    // --- Gore: drag trails, claws, splatters ------------------------------
    if(settings.goreTrails) {
        // Targets for drag trails: passages (two-sided, open, no special) and
        // dark corners (wall ends in sectors darker than the start).
        struct Target { Point p;int sector;bool passage; };
        std::vector<Target> targets;
        for(int i=0;i<numlines;++i) {
            const line_t &l=lines[i];
            if(!l.frontsector||!l.backsector||l.special)continue;
            int f=int(l.frontsector-sectors),b=int(l.backsector-sectors);
            if(moving[f]||moving[b])continue;
            float top=std::min(ceilZ(l.frontsector),ceilZ(l.backsector)),bottom=std::max(floorZ(l.frontsector),floorZ(l.backsector));
            if(top-bottom<56||std::abs(floorZ(l.frontsector)-floorZ(l.backsector))>0.5f)continue;
            Point a={units(l.v1->x),units(l.v1->y)},bb={units(l.v2->x),units(l.v2->y)};
            if(std::hypot(bb.x-a.x,bb.y-a.y)<40)continue;
            targets.push_back({{(a.x+bb.x)*0.5f,(a.y+bb.y)*0.5f},f,true});
        }
        for(const Wall &w:walls) {
            const sector_t &sec=sectors[w.sector];
            if(sec.lightlevel>128)continue;
            Point a=w.a,b=w.b;float ex=b.x-a.x,ey=b.y-a.y,len=std::hypot(ex,ey);if(len<32)continue;
            Point n={ey/len,-ex/len};
            targets.push_back({{a.x+ex/len*16+n.x*16,a.y+ey/len*16+n.y*16},w.sector,false});
        }
        auto drag=[&](Point from,uint32_t own,float maxLength,const Point *toward) {
            int s=sectorOf(from.x,from.y);
            if(!usable(s))return false;
            float C=sectorCorruption(s);
            // Candidate directions: toward targets 64-288 away, or the given point.
            struct Option { float angle,length; };
            std::vector<Option> options;
            auto consider=[&](Point to) {
                float d=std::hypot(to.x-from.x,to.y-from.y);
                if(d<104||d>(toward?400:288))return;
                float got=openRun(from,to,s,20);
                got=std::min({got,maxLength,d-20});
                if(got>=88)options.push_back({std::atan2(to.y-from.y,to.x-from.x),got});
            };
            if(toward)consider(*toward);
            else for(const Target &t:targets)if(std::abs(t.p.x-from.x)<300&&std::abs(t.p.y-from.y)<300)consider(t.p);
            if(options.empty())return false;
            const Option &o=options[hash32(own^0x6au)%options.size()];
            float length=o.length,half=length*0.5f,cx=from.x+std::cos(o.angle)*half,cy=from.y+std::sin(o.angle)*half;
            if(!apart({cx,cy},half*0.6f,0.5f))return false;
            bool fresh=unit(own,20)<0.2f+0.35f*C;
            int variant=V_DRAG+(fresh?0:3)+int(hash32(own^0x6bu)%3);
            if(!place(K_DRAG,variant,s,cx,cy,half,16,o.angle,unit(own,21)<0.5f,fresh?0.5f:0))return false;
            for(float t=0;t<=1.01f;t+=0.25f)taken.push_back({{from.x+std::cos(o.angle)*length*t,from.y+std::sin(o.angle)*length*t},14});
            return true;
        };
        // From corpses, in any episode.
        for(size_t k=0;k<corpses.size();++k) {
            uint32_t own=hash32(seed^(uint32_t)k*0x7feb352du^0xc0ffu);
            float C=sectorCorruption(sectorOf(corpses[k].x,corpses[k].y));
            if(unit(own,1)>=std::min(0.95f,(0.45f+0.4f*C)*amount))continue;
            drag(corpses[k],own,192,nullptr);
        }
        // Trails to the lair: between monster starts in corrupted areas.
        int lairCap=(int)std::lround((2+10*corruptionSum/std::max(1,numsectors))*amount);
        int lairs=0;
        for(size_t i=0;i<monsters.size()&&lairs<lairCap;++i) {
            uint32_t own=hash32(seed^(uint32_t)i*0x2c1b3c6du^0x1a1au);
            int s=sectorOf(monsters[i].x,monsters[i].y);
            float C=sectorCorruption(s),g=smooth(0.3f,0.9f,C)*std::min(1.0f,monstersNear(monsters[i],320)/3.0f);
            if(unit(own,1)>=0.35f*g*amount)continue;
            // Toward a cluster's heart: monsters 160-384 away with most
            // others near them, the best three tried.
            std::vector<std::tuple<int,uint32_t,size_t>> hearts;
            for(size_t j=0;j<monsters.size();++j) {
                float d=std::hypot(monsters[j].x-monsters[i].x,monsters[j].y-monsters[i].y);
                if(j==i||d<160||d>384)continue;
                hearts.push_back({-monstersNear(monsters[j],192),hash32(own^(uint32_t)j),j});
            }
            std::sort(hearts.begin(),hearts.end());
            Point from={monsters[i].x+(unit(own,2)-0.5f)*40,monsters[i].y+(unit(own,3)-0.5f)*40};
            if(!clearOf(from.x,from.y,1))continue;
            for(size_t h=0;h<hearts.size()&&h<3;++h)
                if(drag(from,own^(uint32_t)h,208,&monsters[std::get<2>(hearts[h])])){++lairs;break;}
        }
        // Arenas: on open floor where monsters gather, claw streaks and
        // smeared drags toward a way out.
        for(size_t k=0;k<floorSpots.size();++k) {
            const FloorSpot &f=floorSpots[k];
            float C=sectorCorruption(f.sector),g=smooth(0.35f,0.9f,C)*std::min(1.0f,monstersNear(f.p,384)/4.0f);
            uint32_t own=hash32(seed^(uint32_t)k*0x1b873593u^0xa7e4u);
            if(g<=0||unit(own,1)>=std::min(0.6f,0.16f*g*amount))continue;
            Point c={f.p.x+(unit(own,2)-0.5f)*32,f.p.y+(unit(own,3)-0.5f)*32};
            if(sectorOf(c.x,c.y)!=f.sector||guardDistance(c)<40||!clearOf(c.x,c.y,1))continue;
            if(unit(own,4)<0.55f) {drag(c,own,160,nullptr);continue;}
            bool fresh=unit(own,5)<0.25f+0.35f*C;
            float angle=unit(own,6)*2*doomPi;
            if(!apart(c,32)||openRun({c.x-std::cos(angle)*36,c.y-std::sin(angle)*36},{c.x+std::cos(angle)*36,c.y+std::sin(angle)*36},f.sector,20)<64)continue;
            if(place(K_CLAW,V_CLAW+(fresh?0:2)+int(own%2),f.sector,c.x,c.y,36,10,angle,unit(own,7)<0.5f,fresh?0.45f:0))taken.push_back({c,30});
        }
        // Splatter clusters at wall feet, some with a low splash on the
        // wall; claw streaks a little out from the wall.
        for(size_t k=0;k<spots.size();++k) {
            const Spot &spot=spots[k];const Wall &wall=walls[spot.wall];
            int s=wall.sector;
            float C=sectorCorruption(s);
            int near=monstersNear(spot.p,384);
            bool corpse=corpseNear(spot.p,128);
            float g=smooth(0.35f,0.9f,C)*(0.35f+0.65f*std::min(1.0f,near/4.0f))+(corpse?0.5f:0.0f);
            if(g<=0)continue;
            uint32_t own=hash32(seed^(uint32_t)k*0x9e3779b1u^0x6e7eu);
            if(unit(own,1)>=std::min(0.75f,0.2f*g*amount))continue;
            bool fresh=unit(own,2)<0.25f+0.35f*C;
            Point p=spot.p,n=spot.n;
            if(unit(own,3)<0.7f) {
                int variant=V_SPLAT+(fresh?0:2)+int(own%2);
                Point c={p.x+n.x*17,p.y+n.y*17};
                if(spot.endDistance<26||sectorOf(c.x,c.y)!=s||guardDistance(c)<24||!clearOf(c.x,c.y,1)||!apart(c,18))continue;
                // The image's v=0 row lies along the wall.
                float angle=std::atan2(n.y,n.x)+doomPi*0.5f;
                if(!place(K_SPLAT,variant,s,c.x,c.y,22,18,angle,false,fresh?0.5f:0))continue;
                taken.push_back({c,18});
                if(wall.section<0||unit(own,4)>=0.6f||spot.endDistance<20)continue;
                WallSpan span;if(!wallSpan(lines[wall.line],wall.side,wall.section,span))continue;
                const Image &image=filthImage(V_WALL+(fresh?0:2)+int((own>>4)%2),false);
                float ex=span.b.x-span.a.x,ey=span.b.y-span.a.y,len=std::hypot(ex,ey);
                if(len<24||span.top-span.bottom<24)continue;
                float tx=ex/len,ty=ey/len,along=std::clamp(((p.x-span.a.x)*ex+(p.y-span.a.y)*ey)/len+(unit(own,5)-0.5f)*10,0.0f,len);
                float u0=std::max(0.0f,along-16),u1=std::min(len,along+16),z0=floorZ(&sectors[s]),z1=std::min(span.top,z0+(float)image.height);
                if(u1-u0<8)continue;
                const line_t &line=lines[wall.line];const sector_t *front=sides[line.sidenum[wall.side]].sector;
                Decal decal;decal.variant=V_WALL+(fresh?0:2)+int((own>>4)%2);decal.sector=int(front-sectors);decal.kind=K_WALL;decal.wall=true;
                decal.nx=ty;decal.ny=-tx;decal.wet=0;
                unsigned mode=MODE_BLOOD|sectorMode(front);
                auto vertex=[&](float u,float z) {
                    Vertex v={span.a.x+tx*u,span.a.y+ty*u,z,(u-(along-16))/32*image.width,(z0+image.height-z),0,mode,0,1,0};
                    bakeWallCoordinates(line,wall.side,u,v);
                    return v;
                };
                decal.first=staticVertices.size();
                quad(staticVertices,vertex(u0,z1),vertex(u1,z1),vertex(u1,z0),vertex(u0,z0));
                decal.count=staticVertices.size()-decal.first;
                decal.x=span.a.x+tx*along;decal.y=span.a.y+ty*along;decal.z=z0+20;decal.reach=24;
                decal.checks={{decal.x-decal.nx*1.5f,decal.y-decal.ny*1.5f,z0+12},{decal.x+decal.nx*4,decal.y+decal.ny*4,z0-1}};
                decals.push_back(std::move(decal));++counts[K_WALL];
            } else if(C>=0.45f||sectorHellKind(s)) {
                int variant=V_CLAW+(fresh?0:2)+int(own%2);
                float out=28+28*unit(own,6);
                Point c={p.x+n.x*out,p.y+n.y*out};
                // Dragged toward the wall, or along it.
                float angle=unit(own,7)<0.5f?std::atan2(-n.y,-n.x)+(unit(own,8)-0.5f)*0.6f:std::atan2(n.x,-n.y)+(unit(own,8)<0.5f?0:doomPi);
                if(sectorOf(c.x,c.y)!=s||guardDistance(c)<40||!clearOf(c.x,c.y,1)||!apart(c,32)||openRun({c.x-std::cos(angle)*36,c.y-std::sin(angle)*36},{c.x+std::cos(angle)*36,c.y+std::sin(angle)*36},s,20)<64)continue;
                if(place(K_CLAW,variant,s,c.x,c.y,36,10,angle,unit(own,9)<0.5f,fresh?0.45f:0))taken.push_back({c,30});
            }
        }
    }
    double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    if(M_CheckParm((char*)"-filthlog")) {
        for(const Decal &d:decals) {
            float floor=floorZ(&sectors[d.sector]),dist=d.wall?96.0f:120.0f,vx=d.x+dist,vy=d.y;
            bool found=false;
            for(float tryDist:{d.wall?96.0f:140.0f,100.0f,72.0f})for(int k=0;k<8&&!found;++k) {
                float a=k*doomPi/4,cx=std::cos(a),cy=std::sin(a);
                if(d.wall&&cx*d.nx+cy*d.ny<0.5f)continue;
                bool open=true;
                for(float t=8;t<=tryDist&&open;t+=8) {
                    const sector_t &at=sectors[sectorOf(d.x+cx*t,d.y+cy*t)];
                    open=std::abs(floorZ(&at)-floor)<=24&&ceilZ(&at)-floorZ(&at)>=56&&ceilZ(&at)>=floor+56;
                }
                WallHit hit;
                if(!open||firstSolidWall(d.x+cx*2,d.y+cy*2,floor+41,cx,cy,0,tryDist-2,hit))continue;
                vx=d.x+cx*tryDist;vy=d.y+cy*tryDist;found=true;
            }
            float eye=floorZ(&sectors[sectorOf(vx,vy)])+41;
            float angle=std::atan2(d.y-vy,d.x-vx)*180/doomPi,pitch=std::atan2(d.z-eye,std::hypot(d.x-vx,d.y-vy))*180/doomPi;
            fprintf(stderr,"3D filth: %s variant %d sector %d (corruption %.2f) at %.0f %.0f %.0f length %.0f angle %.0f view %.0f %.0f %.0f %.0f\n",
                    kindName[d.kind],d.variant,d.sector,sectorCorruption(d.sector),d.x,d.y,d.z,2*d.halfU,d.angle*180/doomPi,vx,vy,angle,pitch);
        }
    }
    int usableSectors=0;for(int i=0;i<numsectors;++i)usableSectors+=usable(i);
    fprintf(stderr,"3D filth: map hash %08x, corruption avg %.2f (flesh sectors %d), monsters %d, corpses %d, wall spots %d, usable sectors %d/%d: "
                   "bile pools %d, bile trails %d, stains %d, drag trails %d, claw streaks %d, splatters %d, wall splashes %d (%.1f ms).\n",
            seed,corruptionSum/std::max(1,numsectors),fleshSectors,(int)monsters.size(),(int)corpses.size(),(int)spots.size(),usableSectors,numsectors,
            counts[K_POOL],counts[K_TRAIL],counts[K_STAIN],counts[K_DRAG],counts[K_CLAW],counts[K_SPLAT],counts[K_WALL],ms);
}

// Solid maps: a decal goes once a crater reaches it.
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
} // namespace

static void buildFilthFrame(const Uniforms &camera);
// -filthprofile: the average cost per frame, every 256 frames.
void buildFilth(const Uniforms &camera) {
    static const bool profiling=M_CheckParm((char*)"-filthprofile")!=0;
    if(!profiling){buildFilthFrame(camera);return;}
    static double total=0;static int frames=0;
    auto start=std::chrono::steady_clock::now();
    buildFilthFrame(camera);
    total+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    if(++frames==256){fprintf(stderr,"3D filth: %.4f ms a frame\n",total/frames);total=0;frames=0;}
}
static void buildFilthFrame(const Uniforms &camera) {
    if((!settings.bilePools&&!settings.goreTrails)||gamestate!=GS_LEVEL||levelSerial!=r_levelserial||floors.empty()||
       sectorFloors.size()<(size_t)numsectors||SV_Scene())return;
    if(builtLevel!=r_levelserial||builtKey!=settingsKey()) {builtLevel=r_levelserial;builtKey=settingsKey();build();}
    if(decals.empty())return;
    refreshHidden();
    const bool debug=settings.autoDetailDebug!=0;
    const float ex=camera.eye[0],ey=camera.eye[1],ez=camera.eye[2];
    const float fx=camera.forward[0],fy=camera.forward[1],fz=camera.forward[2];
    for(size_t k=0;k<decals.size();++k) {
        const Decal &decal=decals[k];
        if(decal.hidden||!decal.count)continue;
        float dx=decal.x-ex,dy=decal.y-ey,dz=decal.z-ez,distance=std::sqrt(dx*dx+dy*dy+dz*dz);
        if(distance-decal.reach>1024||dx*fx+dy*fy+dz*fz<-decal.reach)continue;
        if(decal.wall?(ex-decal.x)*decal.nx+(ey-decal.y)*decal.ny<=0:ez<decal.z)continue; // the back of it
        const sector_t *sector=&sectors[decal.sector];
        filthImage(decal.variant,debug);
        auto &out=batches[filthKeyBase+decal.variant+(debug?256:0)];
        float lift=decalLift(decal.x,decal.y,camera)+0.04f*(k%4)+0.02f;
        float wet=debug?0:decal.wet;
        if(decal.wall) {
            float light=debug?1:lighting(sector);lift+=0.25f;
            for(size_t n=0;n<decal.count;++n) {
                Vertex v=staticVertices[decal.first+n];
                v.x+=decal.nx*lift;v.y+=decal.ny*lift;v.light=light;v.red=0;v.green=1;v.blue=0;
                v.lampTint=debug?0xFFFFFFFFu:0x8CFFFFFFu;
                out.push_back(v);
            }
            continue;
        }
        for(size_t n=0;n<decal.count;++n) {
            Vertex v=staticVertices[decal.first+n];
            unsigned own=v.mode>>MODE_SECTOR_SHIFT; // lit like the sector under each piece
            v.z+=lift;v.light=debug?1:lighting(own>0&&own<=(unsigned)numsectors?&sectors[own-1]:sector);v.red=wet;v.green=1;v.blue=0;
            v.lampTint=debug?0xFFFFFFFFu:0x8CFFFFFFu; // the glow mask at a little over half: faint
            out.push_back(v);
        }
    }
}
void filthShutdown() {
    decals.clear();staticVertices.clear();nearestCache.clear();leafSector.clear();
    builtLevel=~0u;builtKey=-1;hiddenRevision=~0u;
}
} // namespace doom3d
