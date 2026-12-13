// [personal] Stone debris, voxel half (detail_cards_stone.inc lays the sand,
// gravel, grit and scree cards): loose stones and cobbles fallen out of
// stone and rock walls, small stone piles, gravel mounds, now and then a
// boulder-ish chunk in caves and outdoor rock, and fresh fragments under the
// corner chips of p_demolish.c. Colours are sampled from the source wall's
// texels (stone_palette.inc), mixed with the floor for gravel; charred in hell
// stone areas. Settings stoneDebris, stoneDebrisAmount (own cap, independent
// of detailProps); autoDetailDebug paints them in loud colours.
// Included by detail_props.cpp after Builder (anonymous namespace).
#include "stone_palette.inc"
} // namespace
} // namespace doom3d
extern "C" {
int P_DemolishChipCount(void);
unsigned P_DemolishChipSerial(void);
int P_DemolishChip(int index,float *x,float *y,float *outx,float *outy,float *z,int *texture);
}
namespace doom3d {
namespace {

float stoneAmount() {return settings.stoneDebris?std::clamp(settings.stoneDebrisAmount,0.0f,2.0f):0.0f;}

// Stone palettes: five shades each; models refer to them by index (the
// prop's colour), so the table only grows (keys stay bound to one mesh).
struct StonePal { std::array<Rgb,5> c; bool fresh=false; };
std::vector<StonePal> stonePals;
std::map<std::vector<int>,int> stonePalIndex;
int stonePalette(const StoneShades &wall,const std::array<int,3> &floor,float floorMix,float charred,bool fresh=false) {
    StonePal p;p.fresh=fresh;
    std::vector<int> key;key.push_back(fresh);
    for(int i=0;i<5;++i) {
        std::array<int,3> c;
        for(int k=0;k<3;++k)c[k]=(int)(wall[i][k]+(floor[k]-wall[i][k])*floorMix);
        // Loose stones are dustier and catch more light than the wall face;
        // freshly broken faces lighter still.
        for(int k=0;k<3;++k)c[k]=std::min(255,c[k]*110/100+6+(fresh?16:0));
        c=charColor(c,charred);
        // Snap to PLAYPAL and key on the index, so near-identical palettes share models.
        Rgb rgb={c[0]/255.0f,c[1]/255.0f,c[2]/255.0f};
        int index=paletteIndex(rgb);
        key.push_back(index);p.c[i]=paletteRgb(index);
    }
    auto found=stonePalIndex.find(key);if(found!=stonePalIndex.end())return found->second;
    if(stonePals.size()>=1024)return 0;
    stonePals.push_back(p);
    return stonePalIndex[key]=(int)stonePals.size()-1;
}
const StonePal &stonePalOf(int index) {
    if(stonePals.empty()){StoneShades s;for(auto &c:s)c={110,104,96};stonePalette(s,{110,104,96},0,0);}
    return stonePals[index>=0&&index<(int)stonePals.size()?index:0];
}

// One stone: a lumpy ellipsoid (or an angular one, cut by a few planes),
// lit from above in the palette's shades, sitting on what is below it.
void stoneLump(Grid &g,Rng &rng,const StonePal &p,float cx,float cy,float rx,float ry,float rz,bool angular,int tone) {
    int x0=std::max(0,(int)(cx-rx-1)),x1=std::min(g.w-1,(int)(cx+rx+1)),y0=std::max(0,(int)(cy-ry-1)),y1=std::min(g.d-1,(int)(cy+ry+1));
    int base=g.top(std::max(x0,(int)cx-1),std::max(y0,(int)cy-1),std::min(x1,(int)cx+1),std::min(y1,(int)cy+1));
    if(base>0)base-=1; // settle into the stones below
    float cz=base+rz*0.8f;
    struct Cut { float nx,ny,nz,d; };
    std::vector<Cut> cuts;
    if(angular)for(int i=0;i<3;++i) {
        float a=rng.unit()*6.2832f,e=(rng.unit()-0.3f)*1.2f;
        cuts.push_back({std::cos(a)*std::cos(e),std::sin(a)*std::cos(e),std::sin(e),0.55f+rng.unit()*0.35f});
    }
    uint32_t seed=rng.next();
    for(int x=x0;x<=x1;++x)for(int y=y0;y<=y1;++y)for(int z=base;z<g.h;++z) {
        float dx=(x+0.5f-cx)/rx,dy=(y+0.5f-cy)/ry,dz=(z+0.5f-cz)/rz;
        float d=dx*dx+dy*dy+dz*dz+(hashUnit(x*7+z,y*5-z,seed)-0.5f)*0.35f;
        if(d>1)continue;
        bool cut=false;for(const Cut &c:cuts)if(dx*c.nx+dy*c.ny+dz*c.nz>c.d){cut=true;break;}
        if(cut)continue;
        if(g.get(x,y,z)>=0)continue;
        // Shade: top faces light, the underside dark, a little speckle.
        float up=dz+0.25f*(-dx-dy)*0.5f;
        int s=std::clamp(tone+(up>0.45f?1:up<-0.35f?-1:0)+(hashUnit(x,y*3+z,seed^0x55u)<0.12f?-1:0),0,4);
        g.set(x,y,z,jitter(rng,p.c[s],0.05f));
    }
}
Grid stoneCobble(Rng &rng,const StonePal &p) {
    Grid g(10,10,6);
    float rx=1.8f+rng.unit()*2.3f,ry=1.5f+rng.unit()*1.9f,rz=std::min(rx,ry)*(0.6f+rng.unit()*0.4f)+0.4f;
    stoneLump(g,rng,p,5,5,rx,ry,rz,rng.chance(0.4f),rng.range(1,3));
    if(rng.chance(0.5f))stoneLump(g,rng,p,rng.chance(0.5f)?1.5f:8.5f,2+rng.unit()*6,0.9f,0.8f,0.7f,false,rng.range(1,3));
    return g;
}
Grid stonePile(Rng &rng,const StonePal &p) {
    Grid g(14,14,8);
    int n=rng.range(4,7);
    for(int i=0;i<n;++i) {
        float r=i==0?2.6f+rng.unit()*1.4f:1.0f+rng.unit()*1.8f;
        float a=rng.unit()*6.2832f,dist=i==0?0:1.5f+rng.unit()*3.5f;
        float cx=std::clamp(7+std::cos(a)*dist,r+0.5f,g.w-r-0.5f),cy=std::clamp(7+std::sin(a)*dist,r+0.5f,g.d-r-0.5f);
        stoneLump(g,rng,p,cx,cy,r*(0.8f+rng.unit()*0.4f),r*(0.8f+rng.unit()*0.4f),r*0.7f+0.3f,rng.chance(0.35f),rng.range(1,3));
    }
    return g;
}
Grid stoneGravel(Rng &rng,const StonePal &p) {
    Grid g(15,15,4);
    float height=2+rng.unit()*1.4f,cx=7.5f+(rng.unit()-0.5f)*2,cy=7.5f+(rng.unit()-0.5f)*2,rx=5+rng.unit()*2,ry=4+rng.unit()*2.5f;
    uint32_t seed=rng.next();
    for(int x=0;x<g.w;++x)for(int y=0;y<g.d;++y) {
        float d=std::hypot((x+0.5f-cx)/rx,(y+0.5f-cy)/ry)+(hashUnit(x,y,seed)-0.5f)*0.25f;
        int h=d<1?(int)std::lround(height*std::pow(1-d,1.2f)+hashUnit(x,y,seed^3u)*0.6f):0;
        // Loose grains round the foot of the mound.
        if(h==0&&d<1.5f&&hashUnit(x,y,seed^7u)<0.35f*(1.5f-d))h=1;
        for(int z=0;z<std::min(h,g.h);++z) {
            float pick=hashUnit(x*13+z,y,seed^11u);
            int s=pick<0.12f?0:pick<0.4f?1:pick<0.75f?2:pick<0.93f?3:4;
            if(z==h-1&&s<2&&hashUnit(x,y,seed^13u)<0.5f)s+=1;
            g.set(x,y,z,p.c[s]);
        }
    }
    // A few bigger stones half buried in it.
    for(int i=rng.range(1,3);i>0;--i)stoneLump(g,rng,p,3+rng.unit()*9,3+rng.unit()*9,1.0f+rng.unit()*0.6f,1.0f+rng.unit()*0.6f,0.8f,false,rng.range(1,3));
    return g;
}
Grid stoneBoulder(Rng &rng,const StonePal &p) {
    Grid g(17,15,11);
    float rx=5.0f+rng.unit()*2.5f,ry=4.0f+rng.unit()*2.2f,rz=2.8f+rng.unit()*1.6f; // wider than tall: it has settled
    stoneLump(g,rng,p,8.5f,7.5f,rx,ry,rz,true,2);
    // A crack: a dark band across it.
    float a=rng.unit()*3.1416f,ca=std::cos(a),sa=std::sin(a),off=(rng.unit()-0.5f)*2;
    for(int x=0;x<g.w;++x)for(int y=0;y<g.d;++y)for(int z=0;z<g.h;++z) {
        if(g.get(x,y,z)<0)continue;
        float t=(x+0.5f-8.5f)*ca+(y+0.5f-7.5f)*sa-off+(z-3)*0.3f;
        if(std::abs(t)<0.5f&&(g.get(x,y,z+1)<0||g.get(x+1,y,z)<0||g.get(x-1,y,z)<0||g.get(x,y+1,z)<0||g.get(x,y-1,z)<0))g.set(x,y,z,p.c[0]*0.85f);
    }
    // Stones broken off at its foot.
    for(int i=rng.range(2,4);i>0;--i) {
        float b=rng.unit()*6.2832f;
        float cx=std::clamp(8.5f+std::cos(b)*(rx+0.8f),1.2f,g.w-1.2f),cy=std::clamp(7.5f+std::sin(b)*(ry+0.8f),1.2f,g.d-1.2f);
        stoneLump(g,rng,p,cx,cy,0.8f+rng.unit()*0.8f,0.8f+rng.unit()*0.7f,0.7f,true,rng.range(1,3));
    }
    return g;
}
Grid stoneFresh(Rng &rng,const StonePal &p) {
    Grid g(12,12,4);
    for(int i=rng.range(3,6);i>0;--i)
        stoneLump(g,rng,p,2+rng.unit()*8,2+rng.unit()*8,0.7f+rng.unit()*1.3f,0.6f+rng.unit()*1.0f,0.6f+rng.unit()*0.7f,true,rng.range(2,4));
    // Fine light dust round the fragments.
    for(int i=0;i<10;++i){int x=rng.range(0,g.w-1),y=rng.range(0,g.d-1);if(g.get(x,y,0)<0)g.set(x,y,0,p.c[rng.range(3,4)]);}
    return g;
}
Grid stoneModel(int kind,Rng &rng,int color) {
    const StonePal &p=stonePalOf(color);
    switch(kind) {
    case K_COBBLE: return stoneCobble(rng,p);
    case K_STONEPILE: return stonePile(rng,p);
    case K_GRAVEL: return stoneGravel(rng,p);
    case K_BOULDER: return stoneBoulder(rng,p);
    default: return stoneFresh(rng,p);
    }
}
unsigned stoneSettingsKey() {
    return stoneAmount()>0?(unsigned)std::lround(stoneAmount()*100)+1+((unsigned)P_DemolishChipSerial()<<8):0u;
}

// Placement: along wall feet and in corners by how stony the wall and floor
// are, under the demolish chips, and a few on open stony floors. Own cap,
// per sector cap, the props' clearances (Builder::place).
void stoneDebris(Builder &b,const std::vector<std::vector<int>> &atVertex) {
    float amount=stoneAmount();
    if(amount<=0)return;
    stoneShadeCache.clear();
    b.stoneCap=(size_t)std::lround(70*amount);
    const int sectorCap=2+(int)std::lround(2*amount);
    std::vector<int> perSector(numsectors,0);
    std::array<int,K_COUNT> before=b.counts;
    auto sectorAt=[](float x,float y){return int(R_PointInSubsector((fixed_t)(x*FRACUNIT),(fixed_t)(y*FRACUNIT))->sector-sectors);};
    auto floorColor=[](int pic)->std::array<int,3> {
        if(pic<0||pic>=numflats||pic==skyflatnum)return {110,104,96};
        const auto &f=averageColor(lumpImage(firstflat+flattranslation[pic],true));
        return {(int)(f[0]*255),(int)(f[1]*255),(int)(f[2]*255)};
    };
    auto put=[&](int kind,float x,float y,int sector,uint32_t h,int color) {
        if(sector<0||sector>=numsectors||perSector[sector]>=sectorCap)return false;
        if(!b.place(kind,x,y,sector,h,color))return false;
        ++perSector[sector];return true;
    };
    auto radiusOf=[&](int kind,uint32_t h,int color){return models[modelFor(kind,(int)(hash32(h^0x5bd1e995u)%variants),color,false)]->radius;};
    int stonySectors=0;
    std::vector<char> stony(numsectors,0),stonyWall(numsectors,0);
    // 1. Wall feet and corners, in hashed slot order (the cap must not favour low line numbers).
    struct Slot { int line,side,k; uint32_t order; };
    std::vector<Slot> slots;
    for(int i=0;i<numlines;++i)for(int side=0;side<2;++side) {
        const line_t &l=lines[i];
        if(l.sidenum[side]<0||l.special)continue;
        float length=std::hypot(units(l.dx),units(l.dy));
        for(int k=0;k<std::max(1,(int)(length/40));++k)
            slots.push_back({i,side,k,hash32(b.seed^(uint32_t)(i*4+side)*0x2c1b3c6du^(uint32_t)k*0x297a2d39u^0x570e5u)});
    }
    std::sort(slots.begin(),slots.end(),[](const Slot &a,const Slot &c){return a.order<c.order;});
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
        else continue;
        StoneSurface wall=stoneWall(texture);
        bool sandy=false;StoneSurface floor=stoneFloor(own.floorpic,sandy);
        bool outdoor=own.ceilingpic==skyflatnum;
        // Clean tech walls take almost nothing even on a stony floor.
        float score=wall.weight+floor.weight*(wall.weight>0.15f?0.5f:0.2f);
        if(sectorHellKind(sector)==1)score*=0.5f;
        if(outdoor)score*=1.2f;
        if(score<0.12f)continue;
        if(!stony[sector]){stony[sector]=1;++stonySectors;}
        if(wall.weight>=0.15f)stonyWall[sector]=1;
        float ax=units(l.v1->x),ay=units(l.v1->y),dx=units(l.dx),dy=units(l.dy),length=std::hypot(dx,dy);
        if(length<16)continue;
        float ux=dx/length,uy=dy/length,nx=uy,ny=-ux;
        if(slot.side==1){nx=-nx;ny=-ny;}
        int slotsHere=std::max(1,(int)(length/40));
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
        uint32_t h=hash32(slot.order^0x9e3779b9u);
        float p=std::min(0.6f,0.075f*score*amount*(corner?2.5f:1.0f));
        if(unitOf(h)>=p)continue;
        bool rocky=wall.kind==1||wall.kind==3||wall.kind==5||(floor.kind==1&&floor.weight>=0.8f);
        bool roomy=units(own.ceilingheight-own.floorheight)>=96&&(outdoor||!other||rocky);
        float v=unitOf(hash32(h^0x1234567u));
        int kind;
        if(wall.kind==4||wall.weight<0.15f)kind=v<0.7f?K_COBBLE:K_GRAVEL;
        else if(rocky)kind=v<0.3f?K_COBBLE:v<0.55f?K_STONEPILE:v<0.8f?K_GRAVEL:(roomy?K_BOULDER:K_STONEPILE);
        else kind=v<0.5f?K_COBBLE:v<0.8f?K_STONEPILE:K_GRAVEL;
        if(outdoor&&sandy&&kind==K_BOULDER&&unitOf(h>>9)<0.5f)kind=K_GRAVEL;
        // Colours: the wall's own stones ("fallen out of the wall"), gravel
        // mixed with the floor; floor shades where the floor is what is stony.
        StoneShades shades=wall.weight>=0.15f?wallStoneShades(texture):floorStoneShades(own.floorpic);
        float mix=kind==K_COBBLE?0.0f:kind==K_BOULDER?0.1f:kind==K_STONEPILE?0.15f:0.35f;
        int color=stonePalette(shades,floorColor(own.floorpic),mix,stoneCharred(sector,wall));
        float radius=radiusOf(kind,h,color);
        float x,y,depth=radius+1+unitOf(h>>12)*4;
        if(corner) {
            float along=radius+2+unitOf(h>>9)*4;
            x=cornerX+ux*alongSign*along+nx*depth;y=cornerY+uy*alongSign*along+ny*depth;
        } else {
            float t=std::clamp(((slot.k+0.5f)*length/slotsHere+(unitOf(h>>4)-0.5f)*16)/length,0.0f,1.0f);
            x=ax+dx*t+nx*depth;y=ay+dy*t+ny*depth;
        }
        bool placed=put(kind,x,y,sector,h,color);
        if(placed&&M_CheckParm((char*)"-detailpropslog")) // a -renderview spot out in the room, looking at it
            {char name[9]={};if(texture>0)R_TextureName(texture,name);
             fprintf(stderr,"  stone %s at %.0f %.0f view %.0f %.0f %.0f light %d wall %s\n",kindNames[kind],x,y,x+nx*110,y+ny*110,std::atan2(-ny,-nx)*180/doomPi,own.lightlevel,name);}
        if(placed&&kind!=K_GRAVEL&&unitOf(h>>20)<0.35f) {
            // A companion stone or two rolled a little further out.
            uint32_t h2=hash32(h^0xabcdef1u);
            float out=depth+radius+4+unitOf(h2)*8,side=(unitOf(h2>>8)-0.5f)*16;
            put(K_COBBLE,x-nx*depth+nx*out+ux*side,y-ny*depth+ny*out+uy*side,sector,h2,stonePalette(shades,floorColor(own.floorpic),0.0f,stoneCharred(sector,wall)));
        }
    }
    // 2. Fresh fragments under the corner chips (solid maps, Auto demolish).
    int chips=P_DemolishChipCount();
    for(int i=0;i<chips;++i) {
        float cx,cy,ox,oy,cz;int texture;
        if(!P_DemolishChip(i,&cx,&cy,&ox,&oy,&cz,&texture))continue;
        uint32_t h=hash32(b.seed^(uint32_t)((int)cx*73856093)^(uint32_t)((int)cy*19349663)^0xf2e54u);
        // Chips in stone shed a fragment or two; in plaster and metal only now and then one.
        bool stoneWallHere=stoneWall(texture).weight>=0.15f;
        int pieces=stoneWallHere?1+(unitOf(h)<0.4f):unitOf(h)<0.5f;
        for(int k=0;k<pieces;++k) {
            uint32_t hk=hash32(h+(uint32_t)k*0x632be5abu);
            float dist=9+unitOf(hk)*8,side=(unitOf(hk>>8)-0.5f)*10;
            float x=cx+ox*dist-oy*side,y=cy+oy*dist+ox*side;
            int sector=sectorAt(x,y);
            if(sector<0||sector>=numsectors||!b.eligible[sector])continue;
            StoneSurface wall=stoneWall(texture);
            int color=stonePalette(wallStoneShades(texture),floorColor(sectors[sector].floorpic),0.05f,stoneCharred(sector,wall)*0.5f,true);
            put(K_FRESH,x,y,sector,hk,color);
        }
    }
    // 3. Open stony floors: a few loose stones and gravel out in the room.
    for(int s=0;s<numsectors;++s) {
        if(!b.eligible[s])continue;
        bool sandy=false;StoneSurface floor=stoneFloor(sectors[s].floorpic,sandy);
        if(floor.weight<0.5f)continue;
        // A stony floor among clean walls (dirt in a tech yard) gets less, and never a boulder.
        bool walled=stonyWall[s]!=0;
        if(!stony[s]){stony[s]=1;++stonySectors;}
        float x0=1e9f,y0=1e9f,x1=-1e9f,y1=-1e9f;
        for(int j=0;j<sectors[s].linecount;++j) {
            const line_t &l=*sectors[s].lines[j];
            for(const vertex_t *v:{l.v1,l.v2}){x0=std::min(x0,units(v->x));y0=std::min(y0,units(v->y));x1=std::max(x1,units(v->x));y1=std::max(y1,units(v->y));}
        }
        if(x1-x0<64||y1-y0<64)continue;
        bool outdoor=sectors[s].ceilingpic==skyflatnum;
        uint32_t hs=hash32(b.seed^(uint32_t)s*0x85ebca6bu^0x5a17e5u);
        float want=std::min(3.0f,(x1-x0)*(y1-y0)/60000.0f*floor.weight*amount*(outdoor?1.2f:1.0f)*(walled?1.0f:0.35f));
        int n=(int)want+(unitOf(hs)<want-(int)want);
        if(sectorHellKind(s)==1)n/=2;
        StoneShades shades=floorStoneShades(sectors[s].floorpic);
        float charred=stoneCharred(s,floor);
        for(int k=0;k<n;++k)for(int attempt=0;attempt<3;++attempt) {
            uint32_t h=hash32(hs+(uint32_t)(k*8+attempt)*0x9e3779b9u);
            float v=unitOf(h>>3);
            int kind=v<0.5f?K_COBBLE:v<0.8f?K_GRAVEL:(!walled?K_COBBLE:floor.kind==1&&(outdoor||x1-x0>256)&&unitOf(h>>17)<0.4f?K_BOULDER:K_STONEPILE);
            float x=x0+(x1-x0)*(0.1f+0.8f*unitOf(h)),y=y0+(y1-y0)*(0.1f+0.8f*unitOf(h>>11));
            int color=stonePalette(shades,floorColor(sectors[s].floorpic),0.0f,charred);
            if(put(kind,x,y,s,h,color))break;
        }
    }
    std::string summary;
    for(int k=K_STONE;k<K_COUNT;++k){summary+=k>K_STONE?", ":" ";summary+=kindNames[k];summary+=' ';summary+=std::to_string(b.counts[k]-before[k]);}
    fprintf(stderr,"3D stone debris (props): %zu of %zu in %d stony sectors, %d chips:%s.\n",b.stonePlaced,b.stoneCap,stonySectors,chips,summary.c_str());
}
