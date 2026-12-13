// [personal] Stone debris, flat half (detail_props_stone.inc places the voxel
// stones): sand drifts and gravel spreads along the feet of stone and rock
// walls, thinning outward; grit scatters, scree fans under rocky walls, sand
// and dust heaped in corners; a little grit out on stony floors. The art is
// drawn per palette: the wall's own stone shades (sampled from its texels,
// stone_palette.inc) and the floor's, charred in hell stone areas. Settings
// stoneDebris, stoneDebrisAmount; debug colour amber.
// Included by detail_cards.cpp before build() (anonymous namespace).
#include "stone_palette.inc"

float stoneCardAmount() {return settings.stoneDebris?std::clamp(settings.stoneDebrisAmount,0.0f,2.0f):0.0f;}
enum { SC_SAND,SC_GRAVEL,SC_GRIT,SC_SCREE,SC_CORNER,SC_TYPES };
const char *stoneCardNames[SC_TYPES]={"sand","gravel","grit","scree","corner"};
constexpr int stoneCardKeyBase=detailKeyBase+0x10000; // clear of the other card keys (variant + 256)
struct StoneCardPal { StoneShades wall,floor; float charred=0; };
std::vector<StoneCardPal> stoneCardPals;
std::map<std::vector<int>,int> stoneCardPalIndex;
int stoneCardPalette(const StoneShades &wall,const StoneShades &floor,float charred) {
    std::vector<int> key;
    for(const auto *set:{&wall,&floor})for(const auto &c:*set)key.push_back(paletteIndex(c[0],c[1],c[2]));
    key.push_back((int)std::lround(charred*8));
    auto found=stoneCardPalIndex.find(key);if(found!=stoneCardPalIndex.end())return found->second;
    if(stoneCardPals.size()>=1024)return 0;
    stoneCardPals.push_back({wall,floor,std::lround(charred*8)/8.0f});
    return stoneCardPalIndex[key]=(int)stoneCardPals.size()-1;
}
// variant = palette*16 + type*2 + sub; key = base + variant*2 + debug.
int stoneCardKey(int variant,bool debug) {return stoneCardKeyBase+variant*2+(debug?1:0);}

Canvas makeStoneArt(int type,int sub,const StoneCardPal &p,uint32_t seed) {
    auto col=[&](std::array<int,3> c)->byte {
        if(p.charred>0)c=charColor(c,p.charred);
        return idx(c);
    };
    // Fine sand: the floor's light tones with a touch of the wall, a little
    // lighter than the floor itself so it reads against it.
    auto sand=[&](int k){k=std::clamp(k,0,2);auto c=mixColor(p.floor[2+k],p.wall[2+k],0.3f);return mixColor(c,{235,225,205},0.22f);};
    auto shadow=mixColor(p.wall[0],{0,0,0},0.25f);
    auto stone=[&](Canvas &c,int x,int y,int w,int h,int shade) {
        // A pebble: lit top-left, darker bottom-right, in the wall's shades,
        // with a drop shadow below and right so it stands off the floor.
        for(int dy=0;dy<=h;++dy)for(int dx=0;dx<=w;++dx) {
            bool body=dx<w&&dy<h;
            if(!body){if((dx==w&&dy>0)||(dy==h&&dx>0))c.put(x+dx,y+dy,col(shadow));continue;}
            int s=std::min(shade,3)+1+(dx==0&&dy==0?1:0)-((dx==w-1&&dy==h-1)&&(w>1||h>1)?1:0); // loose stones catch more light than the wall
            c.put(x+dx,y+dy,col(p.wall[std::clamp(s,0,4)]));
        }
    };
    auto ember=[&](Canvas &c,int x,int y){if(p.charred>0.5f&&hashUnit(x,y,seed^0xe3u)<0.005f)c.put(x,y,idx({72,28,16}));};
    switch(type) {
    case SC_SAND: { // a drift along the wall: dense at the top edge (the wall), in ragged lobes thinning outward
        Canvas c(48,16);
        // Smooth value noise along the wall for the lobes, across both axes for the mottling.
        auto smooth=[&](float x,int salt){int i=(int)std::floor(x);float f=x-i;f=f*f*(3-2*f);return hashUnit(i,salt,seed)*(1-f)+hashUnit(i+1,salt,seed)*f;};
        for(int x=0;x<c.w;++x) {
            float end=std::clamp(std::min(x+0.5f,c.w-0.5f-x)/10.0f,0.0f,1.0f);end=end*end*(3-2*end);
            float lobes=0.55f*smooth(x/7.0f,1)+0.3f*smooth(x/3.0f,2)+0.15f*hashUnit(x,3,seed);
            float d=c.h*(0.2f+0.85f*lobes)*end;
            for(int y=0;y<c.h;++y) {
                float t=(y+0.5f)/std::max(0.5f,d);if(t>1)continue;
                float keep=t<0.45f?0.95f:(1-t)/0.55f*0.8f;
                if(hashUnit(x,y,seed)>=keep)continue;
                float mottle=0.6f*smooth(x/4.0f+y*0.37f,5)+0.4f*hashUnit(x,y,seed^0x5au);
                int k=t>0.78f?0:mottle>0.62f?2:mottle>0.3f?1:0;
                c.put(x,y,col(sand(k)));
                if(hashUnit(x,y,seed^0x77u)<0.03f)c.put(x,y,col(p.wall[1+(int)(hashUnit(x,y,seed^9u)*3)]));
                ember(c,x,y);
            }
        }
        // Grains blown a little beyond the edge.
        for(int i=0;i<18;++i){int x=(int)(hashUnit(i,11,seed)*c.w),y=c.h/2+(int)(hashUnit(i,12,seed)*c.h/2);if(!c.has(x,y))c.put(x,y,col(sand((int)(hashUnit(i,13,seed)*2))));}
        return c;
    }
    case SC_GRAVEL: { // a spread of small pebbles, densest at the wall
        Canvas c(40,16);
        int n=95+sub*25;
        for(int i=0;i<n;++i) {
            float u=hashUnit(i,1,seed),v=std::pow(hashUnit(i,2,seed),1.7f);
            int x=(int)(u*c.w),y=(int)(v*c.h);
            float end=std::min(x+0.5f,c.w-0.5f-x)/10.0f;
            if(end<1&&hashUnit(i,3,seed)>end)continue;
            float big=hashUnit(i,4,seed);
            int w=big<0.45f?1:2,h=big<0.75f?1:2,shade=1+(int)(hashUnit(i,5,seed)*3);
            stone(c,x,y,w,h,shade);
        }
        for(int y=0;y<c.h;++y)for(int x=0;x<c.w;++x)if(!c.has(x,y)&&hashUnit(x,y,seed^0x31u)<0.12f*(1-y/(float)c.h))c.put(x,y,col(sand(0)));
        return c;
    }
    case SC_GRIT: { // a loose scatter of grains
        Canvas c(24,24);
        for(int y=0;y<c.h;++y)for(int x=0;x<c.w;++x) {
            float d=std::hypot(x+0.5f-12,y+0.5f-12)/12;
            if(d>=1||hashUnit(x,y,seed)>=0.4f*std::pow(1-d,1.4f))continue;
            float pick=hashUnit(x,y,seed^5u);
            c.put(x,y,col(pick<0.5f?p.wall[1+(int)(pick*6)%3]:sand((int)(pick*7)%3)));
            ember(c,x,y);
        }
        for(int i=0;i<3+sub*2;++i){int x=4+(int)(hashUnit(i,7,seed)*16),y=4+(int)(hashUnit(i,8,seed)*16);stone(c,x,y,2,1+(i&1),2);}
        return c;
    }
    case SC_SCREE: { // a fan of stones spilled from the wall (top centre), bigger ones rolled furthest
        Canvas c(40,28);
        float lean=(hashUnit(sub,1,seed)-0.5f)*0.5f;
        auto reach=[&](float a){float s=std::max(0.0f,1-std::abs(a-lean)/1.15f);return c.h*(0.7f+0.3f*hashUnit((int)(a*8+16),2,seed))*std::sqrt(s);};
        for(int y=0;y<c.h;++y)for(int x=0;x<c.w;++x) {
            float dx=x+0.5f-20,dy=y+0.5f,a=std::atan2(dx,dy),r=std::hypot(dx,dy),R=reach(a);
            if(r>=R)continue;
            if(hashUnit(x,y,seed^0x41u)<0.5f*(1-r/R))c.put(x,y,col(hashUnit(x,y,seed^3u)<0.6f?sand(1):p.wall[1]));
            ember(c,x,y);
        }
        for(int i=0;i<60+sub*15;++i) {
            float a=lean+(hashUnit(i,4,seed)-0.5f)*2.0f,R=reach(a),r=R*std::pow(hashUnit(i,5,seed),0.7f);
            if(R<2)continue;
            int x=(int)(20+std::sin(a)*r),y=(int)(std::cos(a)*r);
            int size=r>0.6f*R?2+(hashUnit(i,6,seed)<0.3f):1+(hashUnit(i,6,seed)<0.4f);
            stone(c,x-size/2,y,size,std::max(1,size-(int)(hashUnit(i,7,seed)*2)),1+(int)(hashUnit(i,8,seed)*3));
        }
        return c;
    }
    default: { // sand and dust heaped into a corner (top centre), a few pebbles in it
        Canvas c(36,20);
        float R=17*(0.85f+0.15f*hashUnit(sub,1,seed)),wob=hashUnit(sub,2,seed)*6.28f;
        for(int y=0;y<c.h;++y)for(int x=0;x<c.w;++x) {
            float dx=x+0.5f-18,dy=y+0.5f,a=std::atan2(dx,dy);
            float t=std::hypot(dx,dy)/(R*(1+0.12f*std::sin(a*4+wob)+0.08f*std::sin(a*9+wob*2)));
            if(t>=1||hashUnit(x,y,seed)>=0.97f*std::pow(1-t,0.7f))continue;
            auto dust=mixColor(sand(t<0.35f?2:t<0.7f?1:0),{150,146,138},0.2f);
            c.put(x,y,col(dust));
            if(t<0.7f&&hashUnit(x,y,seed^0x99u)<0.06f)stone(c,x,y,1+(hashUnit(x,y,seed^0x9au)<0.4f),1,2);
            ember(c,x,y);
        }
        return c;
    }
    }
}
Image &stoneCardImage(int variant,bool debug) {
    int key=stoneCardKey(variant,debug);
    auto found=images.find(key);if(found!=images.end())return found->second;
    int pal=variant/16,type=(variant/2)%8,sub=variant&1;
    const StoneCardPal &p=stoneCardPals[pal<(int)stoneCardPals.size()?pal:0];
    Canvas c=makeStoneArt(std::min(type,SC_TYPES-1),sub,p,hash32((uint32_t)variant*0x9e3779b9u+0x570eca7du));
    if(debug) {
        byte index=idx({255,176,0});
        for(size_t i=0;i+1<c.px.size();i+=2)if(c.px[i+1])c.px[i]=index;
    }
    return images.emplace(key,upload(c.w,c.h,c.px.data())).first->second;
}
std::array<int,SC_TYPES> stoneCardCounts{};
// -stonecardsdump <dir>: the art of the first palettes as PPM files (stonecard_P_T_S.ppm).
void dumpStoneCards(const char *dir) {
    const byte *pal=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
    for(int p=0;p<std::min<int>(6,(int)stoneCardPals.size());++p)for(int t=0;t<SC_TYPES;++t)for(int sub=0;sub<2;++sub) {
        int variant=p*16+t*2+sub;
        Canvas c=makeStoneArt(t,sub,stoneCardPals[p],hash32((uint32_t)variant*0x9e3779b9u+0x570eca7du));
        char name[1024];snprintf(name,sizeof(name),"%s/stonecard_%d_%d_%d.ppm",dir,p,t,sub);
        FILE *f=fopen(name,"wb");if(!f)continue;
        fprintf(f,"P6 %d %d 255\n",c.w,c.h);
        for(int i=0;i<c.w*c.h;++i){byte rgb[3]={255,0,255};if(c.px[i*2+1])for(int k=0;k<3;++k)rgb[k]=pal[c.px[i*2]*3+k];fwrite(rgb,1,3,f);}
        fclose(f);
    }
}

// Candidates along stony wall feet, in corners and out on stony floors (the
// shared candidate pass applies the K_STONE cap and spacing).
template<class FloorOk,class Guard,class ClearOf,class Candidate>
void placeStoneCards(const std::vector<Edge> &edges,const std::unordered_map<uint64_t,std::vector<int>> &starts,uint32_t seed,float amount,
                     FloorOk floorOk,Guard guardDistance,ClearOf clearOf,Candidate candidate) {
    stoneShadeCache.clear();
    if(stoneCardPals.empty()){StoneShades s;for(auto &c:s)c={110,104,96};stoneCardPalette(s,s,0);}
    const int sectorCap=2+(int)std::lround(5*amount);
    std::vector<int> perSector(numsectors,0);
    auto add=[&](int s,int type,float cx,float cy,float angle,float size,uint32_t own,int pal,float spacing,float hx,float hy) {
        if(perSector[s]>=sectorCap||sectorOf(cx,cy)!=s||guardDistance(Point{cx,cy})<24||!clearOf(cx,cy,8))return;
        ++perSector[s];
        int variant=pal*16+type*2+(int)(own>>7&1);
        bool flip=own&1024;
        candidate(K_STONE,own,cx,cy,spacing,[=]() {
            Card card;card.kind=K_STONE;card.sector=s;card.variant=variant;card.rtype=-1;card.hx=hx;card.hy=hy;
            const Image &image=stoneCardImage(variant,false);
            float hu=image.width*0.5f*size,hv=image.height*0.5f*size;
            flatCard(card,cx,cy,hu,hv,angle,1/size,1/size,image,flip);
            if(card.count){cards.push_back(card);++stoneCardCounts[type];}
        });
    };
    auto footTexture=[&](const Edge &e) {
        const line_t &line=lines[e.line];
        const side_t &sd=sides[line.sidenum[e.side]];
        const sector_t *back=e.side?line.frontsector:line.backsector;
        if(!back||back==sd.sector||floorZ(back)<=floorZ(sd.sector)+1)return (int)sd.midtexture;
        return (int)sd.bottomtexture;
    };
    for(int i=0;i<(int)edges.size();++i) {
        const Edge &e=edges[i];
        int s=e.sector;
        if(!e.floorWall||e.protectedWall||!floorOk(s))continue;
        int texture=footTexture(e);
        StoneSurface wall=stoneWall(texture);
        bool sandy=false;StoneSurface floor=stoneFloor(sectors[s].floorpic,sandy);
        bool outdoor=sectors[s].ceilingpic==skyflatnum;
        float score=wall.weight+floor.weight*(wall.weight>0.15f?0.5f:0.2f);
        if(sectorHellKind(s)==1)score*=0.5f;
        if(outdoor)score*=1.2f;
        if(score<0.12f)continue;
        float charred=stoneCharred(s,wall);
        StoneShades wallShades=wall.weight>=0.15f?wallStoneShades(texture):floorStoneShades(sectors[s].floorpic);
        int pal=stoneCardPalette(wallShades,floorStoneShades(sectors[s].floorpic),charred);
        bool rocky=wall.kind==1||wall.kind==3||wall.kind==5;
        float wallAngle=std::atan2(e.n.x,-e.n.y); // the image's top edge against the wall
        for(float along=24;along<e.length-12;along+=48) {
            uint32_t own=hash32(seed^(uint32_t)i*0x51ed270bu^(uint32_t)(along*16)^0x570ec4dbu);
            if(unit(own,1)>=std::min(0.5f,0.09f*score*amount))continue;
            float v=unit(own,2);
            int type;
            if(outdoor&&v<0.3f)type=SC_SAND;
            else if(wall.kind==4||wall.weight<0.15f)type=v<0.6f?SC_GRIT:SC_SAND;
            else if(rocky)type=v<0.3f?SC_SCREE:v<0.6f?SC_GRAVEL:v<0.8f?SC_GRIT:SC_SAND;
            else type=v<0.35f?SC_GRAVEL:v<0.6f?SC_SAND:v<0.9f?SC_GRIT:SC_SCREE;
            if(sandy&&type==SC_GRIT&&unit(own,3)<0.5f)type=SC_SAND;
            float size=0.9f+0.5f*unit(own,4);
            int height=type==SC_SAND?16:type==SC_GRAVEL?16:type==SC_SCREE?28:24,width=type==SC_SAND?48:type==SC_GRAVEL?40:type==SC_SCREE?40:24;
            float halfV=height*0.5f*size,halfU=width*0.5f*size;
            float u=std::clamp(along+(unit(own,5)-0.5f)*16,halfU*0.6f,std::max(halfU*0.6f,e.length-halfU*0.6f));
            float off=type==SC_GRIT?halfV+2+unit(own,6)*6:halfV-1.5f;
            float cx=e.a.x+e.d.x*u+e.n.x*off,cy=e.a.y+e.d.y*u+e.n.y*off;
            add(s,type,cx,cy,type==SC_GRIT?(int)(own%360)*doomPi/180:wallAngle,size,own,pal,type==SC_GRIT?14.0f:28.0f,e.n.x,e.n.y);
        }
        // Concave floor corners: sand and dust heaped in, sometimes grit beside it.
        auto found=starts.find((uint64_t)s<<32|(uint32_t)e.vb);
        if(found==starts.end())continue;
        for(int j:found->second) {
            const Edge &e2=edges[j];
            if(!e2.floorWall||e2.protectedWall||-(e.d.x*e2.d.y-e.d.y*e2.d.x)<0.5f)continue;
            uint32_t own=hash32(seed^(uint32_t)i*0x2f6b1e3du^(uint32_t)j*0x9b05688cu^0xc0ae5u);
            if(unit(own,1)>=std::min(0.7f,0.4f*score*amount))continue;
            float bx=e.n.x+e2.n.x,by=e.n.y+e2.n.y,bl=std::hypot(bx,by);
            if(bl<0.1f)continue;
            bx/=bl;by/=bl;
            float size=0.85f+0.45f*unit(own,2),halfV=10*size;
            add(s,SC_CORNER,e.b.x+bx*(halfV-1),e.b.y+by*(halfV-1),std::atan2(bx,-by),size,own,pal,20,bx,by);
            if(unit(own,3)<0.4f)add(s,SC_GRIT,e.b.x+bx*(halfV*2+6),e.b.y+by*(halfV*2+6),(int)(own%360)*doomPi/180,0.8f,hash32(own^0x77u),pal,14,bx,by);
        }
    }
    if(int dump=M_CheckParm((char*)"-stonecardsdump");dump&&dump+1<myargc)dumpStoneCards(myargv[dump+1]);
    // Out on stony floors: a grit scatter or a gravel spread or two.
    std::vector<std::array<float,4>> box(numsectors,{1e9f,1e9f,-1e9f,-1e9f});
    for(const Edge &e:edges){auto &b=box[e.sector];b[0]=std::min(b[0],e.a.x);b[1]=std::min(b[1],e.a.y);b[2]=std::max(b[2],e.a.x);b[3]=std::max(b[3],e.a.y);}
    for(int s=0;s<numsectors;++s) {
        if(!floorOk(s)||box[s][2]-box[s][0]<96||box[s][3]-box[s][1]<96)continue;
        bool sandy=false;StoneSurface floor=stoneFloor(sectors[s].floorpic,sandy);
        if(floor.weight<0.6f)continue;
        uint32_t own=hash32(seed^(uint32_t)s*0x7a1f2b3cu^0x9e1e5u);
        float want=std::min(3.0f,(box[s][2]-box[s][0])*(box[s][3]-box[s][1])/50000.0f*floor.weight*amount*(perSector[s]>0?1.0f:0.35f));
        int n=(int)want+(unit(own,1)<want-(int)want);
        int pal=stoneCardPalette(floorStoneShades(sectors[s].floorpic),floorStoneShades(sectors[s].floorpic),stoneCharred(s,floor));
        for(int k=0;k<n;++k) {
            uint32_t piece=hash32(own+(uint32_t)k*0x85ebca6bu);
            float x=box[s][0]+(box[s][2]-box[s][0])*(0.15f+0.7f*unit(piece,2)),y=box[s][1]+(box[s][3]-box[s][1])*(0.15f+0.7f*unit(piece,3));
            add(s,sandy&&unit(piece,4)<0.4f?SC_SAND:SC_GRIT,x,y,(int)(piece%360)*doomPi/180,0.9f+0.3f*unit(piece,5),piece,pal,40,1,0);
        }
    }
}
