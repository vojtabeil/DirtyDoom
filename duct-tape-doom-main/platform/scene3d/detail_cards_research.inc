// [personal] Research clutter for detail_cards.cpp (included inside its
// anonymous namespace, after the other artwork): where the labs and offices
// are, and the flat artwork of what was left there -- broken glass, sheets
// of print, torn scraps, spilled document fans, clipboards, folders, and
// blood-stained or burnt papers. No real text or logos, no key colours.

// ---------------------------------------------------------------------------
// Which rooms are research rooms: wall share of computers, tech panels and
// light fixtures, console flats, room size; smoothed over open neighbours,
// scaled by the episode (E1 most, E2 some, E3/E4 rare), none under the sky.
std::vector<ResearchSector> researchCache;
unsigned researchLevel=~0u;
bool lightFixture(const char *name) {
    return !strncmp(name,"LITE",4)||!strncmp(name,"TLITE",5)||!strncmp(name,"GRNLITE",7)||!strcmp(name,"CEIL1_2")||!strcmp(name,"CEIL1_3")||!strcmp(name,"CEIL3_4");
}
float episodeResearch() {
    if(gamemode==commercial)return 0.7f;
    switch(gameepisode){case 1:return 1.0f;case 2:return 0.55f;case 3:return 0.12f;case 4:return 0.3f;default:return 0.5f;}
}
const std::vector<ResearchSector> &computeResearch() {
    if(researchLevel==r_levelserial&&researchCache.size()==(size_t)numsectors)return researchCache;
    researchLevel=r_levelserial;
    int n=std::max(0,numsectors);
    researchCache.assign(n,{});
    if(n==0)return researchCache;
    std::vector<float> wall(n,48),comp(n,0),tech(n,0),lite(n,0),hell(n,0);
    std::vector<std::array<float,4>> box(n,{1e9f,1e9f,-1e9f,-1e9f});
    auto grow=[&](int s,const vertex_t *v){auto &b=box[s];float x=units(v->x),y=units(v->y);b[0]=std::min(b[0],x);b[1]=std::min(b[1],y);b[2]=std::max(b[2],x);b[3]=std::max(b[3],y);};
    auto count=[&](int s,int texture,float length) {
        if(texture<=0||texture>=numtextures)return;
        char name[9]={};R_TextureName(texture,name);
        char cls=classify(name,false);
        wall[s]+=length;
        if(lightFixture(name))lite[s]+=length;
        else if(cls=='c')comp[s]+=length;
        else if(cls=='t'||cls=='z')tech[s]+=length;
        else if(cls=='x'){tech[s]+=length*0.35f;comp[s]+=length*0.1f;}
        else if(cls=='h')hell[s]+=length;
    };
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        float length=std::hypot(units(line.dx),units(line.dy));
        for(int side=0;side<2;++side) {
            if(line.sidenum[side]<0)continue;
            const side_t &sd=sides[line.sidenum[side]];
            const sector_t *front=sd.sector,*back=side?line.frontsector:line.backsector;
            int s=int(front-sectors);
            grow(s,line.v1);grow(s,line.v2);
            if(!back||back==front){count(s,sd.midtexture,length);continue;}
            if(back->ceilingheight<front->ceilingheight)count(s,sd.toptexture,length);
            if(back->floorheight>front->floorheight)count(s,sd.bottomtexture,length);
        }
    }
    std::vector<float> raw(n,0),burnt(n,0);
    for(int s=0;s<n;++s) {
        char name[9]={};
        int floor=sectors[s].floorpic,ceil=sectors[s].ceilingpic;
        if(floor>=0&&floor<numflats) {
            memcpy(name,lumpinfo[firstflat+floor].name,8);
            char cls=classify(name,true);
            if(cls=='c')comp[s]+=64;else if(cls=='t')tech[s]+=32;else if(cls=='h')hell[s]+=64;
            wall[s]+=64;
        }
        if(ceil>=0&&ceil<numflats&&ceil!=skyflatnum) {
            memset(name,0,sizeof(name));memcpy(name,lumpinfo[firstflat+ceil].name,8);
            char cls=classify(name,true);
            if(lightFixture(name))lite[s]+=48;else if(cls=='t')tech[s]+=32;else if(cls=='h')hell[s]+=64;
            wall[s]+=64;
        }
        float hellShare=hell[s]/wall[s];
        raw[s]=std::clamp((comp[s]*2.0f+tech[s]*0.6f+lite[s]*1.2f)/wall[s]-hellShare*1.5f,0.0f,1.0f);
        burnt[s]=std::clamp(hellShare*2,0.0f,1.0f);
    }
    // A room is often several sectors (light, trim): blend with open neighbours.
    std::vector<float> sum(n,0),weight(n,0),burntSum(n,0);
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        if(!line.frontsector||!line.backsector||line.frontsector==line.backsector||line.special)continue;
        int a=int(line.frontsector-sectors),b=int(line.backsector-sectors);
        float length=std::hypot(units(line.dx),units(line.dy));
        sum[a]+=raw[b]*length;burntSum[a]+=burnt[b]*length;weight[a]+=length;
        sum[b]+=raw[a]*length;burntSum[b]+=burnt[a]*length;weight[b]+=length;
    }
    float episode=episodeResearch();
    for(int s=0;s<n;++s) {
        float smooth=weight[s]>0?0.55f*raw[s]+0.45f*sum[s]/weight[s]:raw[s];
        float fire=weight[s]>0?0.55f*burnt[s]+0.45f*burntSum[s]/weight[s]:burnt[s];
        const auto &b=box[s];
        float w=b[2]-b[0],h=b[3]-b[1],size=1;
        if(w<40||h<40)size=0.5f;               // a pillar, a ledge, a desk top
        else if(w*h>1100.0f*1100.0f)size=0.5f; // a hangar or a yard
        ResearchSector &out=researchCache[s];
        out.score=sectors[s].ceilingpic==skyflatnum?0:std::clamp(smooth*episode*size,0.0f,1.0f);
        // Burnt by the shared corruption gradient (corruption.cpp), more where
        // hell is stone and fire than flesh, and by the room's own hell walls.
        float corruption=std::clamp((sectorCorruption(s)-0.25f)*1.6f,0.0f,1.0f)*(sectorHellKind(s)?0.75f:1.0f);
        out.burnt=std::clamp(std::max(corruption,fire),0.0f,1.0f);
    }
    return researchCache;
}

// ---------------------------------------------------------------------------
// Artwork. Glass is pale grey-blue with white glints; paper white, yellowed
// or grey; ink a dark grey; stamps a dull plum; blood a dark brown-red.
const std::array<int,3> glassDark={66,80,94},glassMid={124,142,158},glassPale={176,192,206},glassGlint={238,244,250};
const std::array<int,3> paperTones[4]={{216,214,206},{210,198,150},{196,198,196},{184,190,198}};
const std::array<int,3> inkGrey={44,44,48},stampInk={104,58,70},bloodDark={96,14,10},bloodDeep={66,8,6},charBlack={28,22,18},charBrown={98,64,30};
// A filled triangle of glass: lit edge up-left, shadowed edge down-right.
void shard(Canvas &c,Point a,Point b,Point d,uint32_t seed) {
    float area=(b.x-a.x)*(d.y-a.y)-(b.y-a.y)*(d.x-a.x);
    if(std::abs(area)<0.5f)return;
    auto inside=[&](float x,float y) {
        float e0=(b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x),e1=(d.x-b.x)*(y-b.y)-(d.y-b.y)*(x-b.x),e2=(a.x-d.x)*(y-d.y)-(a.y-d.y)*(x-d.x);
        return area>0?(e0>=0&&e1>=0&&e2>=0):(e0<=0&&e1<=0&&e2<=0);
    };
    int x0=(int)std::floor(std::min({a.x,b.x,d.x})),x1=(int)std::ceil(std::max({a.x,b.x,d.x}));
    int y0=(int)std::floor(std::min({a.y,b.y,d.y})),y1=(int)std::ceil(std::max({a.y,b.y,d.y}));
    for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x) {
        if(!inside(x+0.5f,y+0.5f))continue;
        auto color=glassMid;
        if(!inside(x-0.5f,y+0.5f)||!inside(x+0.5f,y-0.5f))color=glassPale;
        else if(!inside(x+1.5f,y+0.5f)||!inside(x+0.5f,y+1.5f))color=glassDark;
        if(hashUnit(x,y,seed)<0.12f)color=glassGlint;
        c.put(x,y,idx(color));
    }
}
void shardAround(Canvas &c,float cx,float cy,float size,uint32_t seed) {
    float turn=hashUnit(1,2,seed)*2*doomPi;
    Point p[3];
    for(int k=0;k<3;++k) {
        float a=turn+k*2.1f+(hashUnit(k,3,seed)-0.5f)*0.9f,r=size*(0.5f+0.6f*hashUnit(k,4,seed));
        p[k]={cx+std::cos(a)*r,cy+std::sin(a)*r};
    }
    shard(c,p[0],p[1],p[2],seed^0x51u);
}
void glints(Canvas &c,int count,float cx,float cy,float spreadX,float spreadY,uint32_t seed,bool towardTop) {
    for(int n=0;n<count;++n) {
        float u=(hashUnit(n,1,seed)+hashUnit(n,2,seed)-1),v=(hashUnit(n,3,seed)+hashUnit(n,4,seed)-1);
        if(towardTop)v=std::abs(v)*2-spreadY/std::max(1.0f,spreadY)*0.5f;
        int x=(int)std::floor(cx+u*spreadX),y=(int)std::floor(cy+v*spreadY);
        float pick=hashUnit(n,5,seed);
        c.put(x,y,idx(pick<0.4f?glassGlint:pick<0.8f?glassPale:glassMid));
        if(hashUnit(n,6,seed)<0.3f)c.put(x+(hashUnit(n,7,seed)<0.5f?1:0),y+(hashUnit(n,7,seed)<0.5f?0:1),idx(glassMid)); // a sliver
    }
}
Canvas makeGlass(int v,uint32_t seed) {
    Canvas c(16,16);
    int pieces=2+(v&1)+int(hash32(seed)%2);
    for(int k=0;k<pieces;++k)
        shardAround(c,4+8*hashUnit(k,10,seed),4+8*hashUnit(k,11,seed),k==0?3.5f+1.5f*hashUnit(k,12,seed):1.6f+1.6f*hashUnit(k,12,seed),seed^(uint32_t)(k*0x9e37u));
    glints(c,12+v*3,8,8,7,7,seed^0x77u,false);
    return c;
}
// Blown in from a window: denser at the wall (the top rows), thinning out.
Canvas makeBlownGlass(int v,uint32_t seed) {
    Canvas c(28,20);
    int pieces=6+v*2;
    for(int k=0;k<pieces;++k) {
        float depth=std::pow(hashUnit(k,11,seed),1.7f);
        shardAround(c,3+22*hashUnit(k,10,seed),2+15*depth,(1.4f+3.2f*hashUnit(k,12,seed))*(1.1f-0.5f*depth),seed^(uint32_t)(k*0x85ebu));
    }
    for(int n=0;n<40+v*10;++n) {
        float depth=std::pow(hashUnit(n,21,seed),1.9f);
        int x=(int)(1+26*hashUnit(n,20,seed)),y=(int)(1+18*depth);
        float pick=hashUnit(n,22,seed);
        c.put(x,y,idx(pick<0.45f?glassGlint:pick<0.8f?glassPale:glassMid));
    }
    return c;
}
// A slightly skewed sheet (12x14) with its print: v picks the layout.
Canvas makeSheetCanvas(int v,uint32_t seed,std::array<int,3> tone) {
    Canvas c(12,14);
    Point corners[4]={{0.5f+1.5f*hashUnit(0,0,seed),0.5f+1.5f*hashUnit(0,1,seed)},{11.5f-1.5f*hashUnit(1,0,seed),0.5f+2*hashUnit(1,1,seed)},
                      {11.5f-1.5f*hashUnit(2,0,seed),13.5f-1.5f*hashUnit(2,1,seed)},{0.5f+2*hashUnit(3,0,seed),13.5f-1.5f*hashUnit(3,1,seed)}};
    auto inside=[&](float x,float y) {
        for(int i=0;i<4;++i){Point a=corners[i],b=corners[(i+1)%4];if((b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x)<0)return false;}
        return true;
    };
    auto ink=mixColor(tone,inkGrey,0.6f),faint=mixColor(tone,inkGrey,0.35f);
    int layout=v%4;
    float crease=hashUnit(5,5,seed);
    for(int y=0;y<14;++y)for(int x=0;x<12;++x) {
        if(!inside(x+0.5f,y+0.5f))continue;
        float shade=0.9f+0.1f*hashUnit(x,y,seed^3u);
        if(std::abs((y-6.5f)-(x-5.5f)*(crease-0.5f))<0.5f&&crease>0.4f)shade-=0.14f; // a fold
        auto color=mixColor({0,0,0},tone,shade);
        bool body=x>=2&&x<=9&&y>=2&&y<=11;
        if(layout==0) {                                                       // header and lines
            if(y==2&&x>=2&&x<=7)color=ink;
            else if(body&&y>=4&&y%2==0&&hashUnit(x/2,y,seed^5u)<0.75f)color=faint;
        } else if(layout==1) {                                                // lines and a stamp
            if(body&&y<=8&&y%2==0&&hashUnit(x/2,y,seed^5u)<0.7f)color=faint;
            float d=std::hypot(x+0.5f-7.5f,y+0.5f-10.5f);
            if(d>1.2f&&d<2.4f&&hashUnit(x,y,seed^7u)<0.8f)color=mixColor(tone,stampInk,0.8f);
        } else if(layout==2) {                                                // a table
            if(body&&(y%3==2||x==2||x==6||x==9))color=faint;
            else if(body&&hashUnit(x,y,seed^5u)<0.25f)color=ink;
        } else {                                                              // a plotted curve
            if(body&&(x==2||y==11))color=ink;
            else if(body) {
                float curve=9-4*(0.5f+0.5f*std::sin((x-2)*0.9f+crease*6));
                if(std::abs(y-curve)<0.6f)color=mixColor(tone,inkGrey,0.75f);
            }
        }
        c.put(x,y,idx(color));
    }
    for(int y=0;y<14;++y)for(int x=0;x<12;++x)
        if(c.has(x,y)&&(!c.has(x-1,y)||!c.has(x+1,y)||!c.has(x,y-1)||!c.has(x,y+1))&&hashUnit(x,y,seed^9u)<0.2f)c.erase(x,y);
    return c;
}
Canvas makeSheet(int v,uint32_t seed) {return makeSheetCanvas(v,seed,paperTones[(v+int(hash32(seed^3u)%2))%4]);}
Canvas makeScraps(int v,uint32_t seed) {
    Canvas c(16,16);
    int pieces=4+v+int(hash32(seed)%3);
    for(int n=0;n<pieces;++n) {
        auto tone=paperTones[int(hashUnit(n,9,seed)*4)%4];
        int x=1+int(hashUnit(n,1,seed)*11),y=1+int(hashUnit(n,2,seed)*11),w=2+int(hashUnit(n,3,seed)*3),h=2+int(hashUnit(n,4,seed)*2);
        for(int dy=0;dy<h;++dy)for(int dx=0;dx<w;++dx) {
            bool corner=(dx==0||dx==w-1)&&(dy==0||dy==h-1);
            if(corner&&hashUnit(x+dx,y+dy,seed^1u)<0.6f)continue;     // torn, not cut
            auto color=mixColor({0,0,0},tone,0.85f+0.15f*hashUnit(x+dx,y+dy,seed^2u));
            if(dy==1&&h>2&&hashUnit(x+dx,n,seed^4u)<0.5f)color=mixColor(tone,inkGrey,0.4f);
            c.put(x+dx,y+dy,idx(color));
        }
    }
    return c;
}
// Sheets spilled in a fan from one corner, the last on top.
Canvas makeFan(int v,uint32_t seed) {
    Canvas c(28,24);
    int sheets=3+v+int(hash32(seed)%2);
    float px=5+3*hashUnit(0,1,seed),py=20-2*hashUnit(0,2,seed);
    for(int k=0;k<sheets;++k) {
        float angle=-0.15f+k*(1.25f/sheets)+(hashUnit(k,3,seed)-0.5f)*0.25f;
        float ca=std::cos(angle),sa=std::sin(angle),slide=k*1.5f*hashUnit(k,4,seed);
        auto tone=paperTones[int(hashUnit(k,5,seed)*4)%4];
        auto ink=mixColor(tone,inkGrey,0.4f),edge=mixColor(tone,{0,0,0},0.22f);
        for(int y=0;y<24;++y)for(int x=0;x<28;++x) {
            // Into the sheet's frame: it runs up (-y) and right from the pivot.
            float dx=x+0.5f-px,dy=py-(y+0.5f);
            float lx=dx*ca+dy*sa-slide,ly=-dx*sa+dy*ca;
            if(lx<0||lx>=10||ly<0||ly>=13)continue;
            auto color=mixColor({0,0,0},tone,0.9f+0.1f*hashUnit(x,y,seed^(uint32_t)k));
            if(lx<0.8f||lx>9.2f||ly<0.8f||ly>12.2f)color=edge;
            else if(int(ly)%2==0&&ly>2&&ly<11&&lx>1.5f&&lx<8.5f&&hashUnit(int(lx/2),int(ly),seed^(uint32_t)(k*31+5))<0.7f)color=ink;
            c.put(x,y,idx(color));
        }
    }
    return c;
}
Canvas makeClipboard(uint32_t seed) {
    Canvas c(12,16);
    std::array<int,3> board={92,78,58},clip={150,150,156},clipDark={70,70,76};
    auto tone=paperTones[int(hash32(seed)%4)];
    for(int y=1;y<16;++y)for(int x=0;x<12;++x) {
        if((x==0||x==11)&&(y==1||y==15))continue;
        auto color=mixColor({0,0,0},board,0.9f+0.1f*hashUnit(x,y,seed));
        if(x>=1&&x<=10&&y>=3&&y<=14) {
            color=mixColor({0,0,0},tone,0.92f+0.08f*hashUnit(x,y,seed^1u));
            if(y>=5&&y%2==1&&x>=2&&x<=9&&hashUnit(x/2,y,seed^2u)<0.75f)color=mixColor(tone,inkGrey,0.4f);
        }
        c.put(x,y,idx(color));
    }
    for(int x=4;x<=7;++x){c.put(x,0,idx(clipDark));c.put(x,1,idx(clip));c.put(x,2,idx(x==4||x==7?clipDark:clip));}
    return c;
}
Canvas makeFolder(uint32_t seed) {
    Canvas c(18,14);
    std::array<int,3> manila={186,156,96},dark={132,108,64};
    auto tone=paperTones[int(hash32(seed)%4)];
    int shift=int(hash32(seed^1u)%3);
    for(int y=1;y<5;++y)for(int x=2+shift;x<15+shift&&x<18;++x)c.put(x,y,idx(mixColor({0,0,0},tone,0.9f+0.1f*hashUnit(x,y,seed))));
    for(int y=3;y<14;++y)for(int x=0;x<16;++x)c.put(x,y,idx(y==13||x==0?dark:mixColor({0,0,0},manila,0.9f+0.1f*hashUnit(x,y,seed^2u))));
    for(int x=1;x<6;++x)c.put(x,2,idx(manila));                        // the tab
    for(int y=6;y<8;++y)for(int x=4;x<10;++x)c.put(x,y,idx(y==6?tone:mixColor(tone,inkGrey,0.4f)));  // a label
    return c;
}
Canvas makeBloody(int v,uint32_t seed) {
    Canvas c=makeSheetCanvas(v+int(hash32(seed)%2),seed,paperTones[v%2]);
    float bx=3+6*hashUnit(0,1,seed),by=4+6*hashUnit(0,2,seed),r=1.8f+1.6f*hashUnit(0,3,seed);
    for(int y=0;y<14;++y)for(int x=0;x<12;++x) {
        if(!c.has(x,y))continue;
        float d=std::hypot(x+0.5f-bx,y+0.5f-by)+(hashUnit(x,y,seed^5u)-0.5f)*1.4f;
        bool drag=v==1&&std::abs((y+0.5f-by)-(x+0.5f-bx)*0.5f)<0.8f&&x>bx;   // a smear across
        if(d<r||drag)c.put(x,y,idx(d<r*0.6f?bloodDeep:bloodDark));
    }
    for(int n=0;n<4;++n){int x=int(hashUnit(n,7,seed)*12),y=int(hashUnit(n,8,seed)*14);if(c.has(x,y))c.put(x,y,idx(bloodDark));}
    return c;
}
// Burnt from one corner in: gone, a black rim, a brown scorch, then paper.
Canvas makeBurnt(int v,uint32_t seed) {
    Canvas c=makeSheetCanvas(v*2+1,seed,{196,180,140});
    float cx=hash32(seed)&1?0.0f:12.0f,cy=hash32(seed)&2?0.0f:14.0f,reach=5+5*hashUnit(0,1,seed)+v*2;
    for(int y=0;y<14;++y)for(int x=0;x<12;++x) {
        if(!c.has(x,y))continue;
        float d=std::hypot(x+0.5f-cx,y+0.5f-cy)+(hashUnit(x,y,seed^3u)-0.5f)*2.5f;
        if(d<reach)c.erase(x,y);
        else if(d<reach+1.3f)c.put(x,y,idx(charBlack));
        else if(d<reach+3.2f)c.put(x,y,idx(charBrown));
    }
    return c;
}
Canvas makeResearchArt(int variant,uint32_t seed) {
    if(variant<V_BLOWN)return makeGlass(variant-V_GLASS,seed);
    if(variant<V_SHEET)return makeBlownGlass(variant-V_BLOWN,seed);
    if(variant<V_SCRAP)return makeSheet(variant-V_SHEET,seed);
    if(variant<V_FAN)return makeScraps(variant-V_SCRAP,seed);
    if(variant<V_CLIP)return makeFan(variant-V_FAN,seed);
    if(variant==V_CLIP)return makeClipboard(seed);
    if(variant==V_FOLDER)return makeFolder(seed);
    if(variant<V_BURNT)return makeBloody(variant-V_BLOODY,seed);
    return makeBurnt(variant-V_BURNT,seed);
}
