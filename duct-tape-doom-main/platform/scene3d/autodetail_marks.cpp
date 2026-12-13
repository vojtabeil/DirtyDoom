/* [personal] Autodetail wall marks: small, deterministic marks of use and
   fighting on the walls, placed from the map itself (its THINGS, lines,
   specials) and what its wall textures are (autodetail_classes.inc, from
   texture-classes.json; names it does not know fall back to the engine's
   material rules). Drawn by world/wear.glsl, kinds 10-19, each with a shape
   and flags of its own (the record's variant), so no two look alike:
   - 10 scrapes at hip height on metal, panels, crates, cement and wood, in
     seven shapes: parallel scrapes, a single long gouge, a chaotic cluster,
     cross-hatching, door-swing arcs (low, by doors), a zig-zag, a tool's
     bright sheen; bright bare metal or dark, one or two texels deep, the
     rim on either side. Mostly near doors, lifts and switches (never on
     them); chaos, hatching and zig-zags more in hell.
   - 11 claw marks: two to five gouges (more for barons and knights), some
     torn out at the end, burned dark on hell walls, by the starts of imps,
     demons, spectres, barons and knights, and a few more in hell maps.
   - 12 scuffs low on corridor walls and beside doorways: boot dashes, a drag
     line along the foot of the wall, heel arcs.
   - 13 bullet pocks where a hitscanner's start faces a wall (sergeants: a
     wide shotgun spray), behind the player start where such a monster sees
     it, and by dead soldiers and players (sometimes a tight burst).
   - 14 cracks: branching cracks from a wall's corner on stone, cement,
     marble, rock and hell stone; a rare few glow like lava in hot hell rooms.
   - 15 rust runs: short stains running down from the top of metal walls,
     ledges and pipes; water stains on the rest.
   - 16 blood smears: a hand smear running down or a drag mark, on the wall
     next to a corpse placed in the map (rare).
   - 17 tally marks: rare groups of four struck through, at eye height.
   - 18 chipped paint on plates, crates, cement and wood: ragged patches of a
     lighter (or darker) layer under it.
   - 19 dents: round dents with a lit rim or stars of short gouges.
   Every mark sits on one wall side (line*2+side) at fixed texels: the
   record holds its left edge in the wall's u (texture) coordinate and its
   bottom height, so marks stay on the texel grid of the wall's artwork.
   The same wall gets different shapes. Never on doors, switches, key
   markers, signs, lights, screens, animated or see-through textures, sky or
   liquid rooms, lines with specials (or walls of the same texture near
   them: secret doors), nor on walls of sectors that move. Caps per map
   (scaled by autoDetailMarksAmount), per sector and per wall. */
#include "internal.h"

namespace doom3d {
namespace {
#include "autodetail_classes.inc"

enum { MK_SCRAPE=10,MK_CLAW=11,MK_SCUFF=12,MK_BULLET=13,MK_CRACK=14,MK_RUST=15,MK_BLOOD=16,MK_TALLY=17,MK_CHIP=18,MK_DENT=19,MK_KINDS=20 };
// Scrape shapes (kind 10, variant & 7).
enum { SC_PARALLEL,SC_GOUGE,SC_CHAOS,SC_HATCH,SC_ARC,SC_ZIGZAG,SC_SHEEN };

// What a wall texture is, for the rules below.
struct WallClass { int cls=ADC_UNKNOWN; unsigned bits=0; };
WallClass classify(int texture) {
    WallClass c;
    if(texture<=0)return c;
    char name[9];R_TextureName(texture,name);
    size_t lo=0,hi=sizeof(adTextures)/sizeof(adTextures[0]);
    while(lo<hi) {
        size_t mid=(lo+hi)/2;int d=strcmp(adTextures[mid].name,name);
        if(d==0){c.cls=adTextures[mid].cls;c.bits=adTextures[mid].bits;return c;}
        if(d<0)lo=mid+1;else hi=mid;
    }
    // Unknown (PWADs, DOOM II): the obvious names, then the material rules.
    auto has=[&](const char *s){return strstr(name,s)!=nullptr;};
    if(!strncmp(name,"SW1",3)||!strncmp(name,"SW2",3))c.cls=ADC_SWITCH;
    else if(has("DOOR"))c.cls=ADC_DOOR;
    else if(has("LITE")||has("LIGHT"))c.cls=ADC_LIGHT_FIXTURE;
    else if(has("SKY"))c.cls=ADC_SKY;
    else if(has("FIRE")||has("LAVA"))c.cls=ADC_FIRE_WALL;
    else if(has("EXIT")||has("SIGN"))c.cls=ADC_SIGN;
    else if(has("COMP")||has("SCREEN"))c.cls=ADC_COMPUTER;
    else if(!strncmp(name,"PLAT",4)||!strncmp(name,"STEP",4))c.cls=ADC_LIFT_STEP;
    else if(!strncmp(name,"MID",3)||has("GRATE")||has("FENCE"))c.cls=ADC_GRATE;
    else if(has("BLOD")||has("FALL"))c.cls=ADC_FLESH_GORE;
    else switch(Game_WallSurface(name)) {
        case GAME_SURFACE_METAL: c.cls=ADC_METAL;break;
        case GAME_SURFACE_STONE: c.cls=ADC_STONE;break;
        case GAME_SURFACE_WOOD: c.cls=ADC_WOOD;break;
        case GAME_SURFACE_FLESH: c.cls=ADC_SKIN;break;
        default: break;
    }
    return c;
}
bool markable(const WallClass &c) {
    const unsigned noBits=ADT_ANIMATED|ADT_MASKED|ADT_READABLE|ADT_EMISSIVE|ADT_EMISSIVE_LOW|ADT_STATUE_RELIEF|
                          ADT_FACE_RELIEF|ADT_SCREENS|ADT_SMALL_LIGHTS|ADT_NEVER_VISIBLE|ADT_BLOOD_FLOW|ADT_BLOOD_DRIP|ADT_SLIME_DRIP;
    if(c.bits&noBits)return false;
    switch(c.cls) {
    case ADC_METAL:case ADC_PIPE:case ADC_CEMENT:case ADC_CRATE:case ADC_TECH_PANEL:case ADC_STONE:
    case ADC_HELL_STONE:case ADC_MARBLE:case ADC_WOOD:case ADC_ROCK:case ADC_SUPPORT_TRIM:case ADC_SKIN: return true;
    default: return false;
    }
}
bool metalish(const WallClass &c) {return c.cls==ADC_METAL||c.cls==ADC_PIPE||c.cls==ADC_SUPPORT_TRIM||((c.bits&ADT_METAL)&&c.cls!=ADC_SKIN);}
bool stoneish(const WallClass &c) {return c.cls==ADC_STONE||c.cls==ADC_CEMENT||c.cls==ADC_MARBLE||c.cls==ADC_HELL_STONE||c.cls==ADC_ROCK;}
bool scrapeable(const WallClass &c) {return metalish(c)||c.cls==ADC_TECH_PANEL||c.cls==ADC_CRATE||c.cls==ADC_CEMENT||c.cls==ADC_WOOD;}
bool hellish(const WallClass &c) {return c.cls==ADC_HELL_STONE||c.cls==ADC_MARBLE||c.cls==ADC_SKIN||c.cls==ADC_ROCK||(c.bits&(ADT_HELL|ADT_FLESH));}
// A door-like or button-like texture: keep marks a little away from it.
bool keepAway(const WallClass &c) {
    return c.cls==ADC_DOOR||c.cls==ADC_SWITCH||c.cls==ADC_KEY_MARKER||c.cls==ADC_DOOR_TRIM||c.cls==ADC_SIGN||c.cls==ADC_HAZARD_SIGN||c.cls==ADC_LIGHT_FIXTURE||c.cls==ADC_COMPUTER;
}

// One wall section a mark may go on: a line side's one-sided wall, or the
// lower or upper part of a two-sided line, between sectors that stay put.
struct Span {
    int line,side,sector,texture;
    float ax,ay,bx,by,len,u0,zlo,zhi;
    float keepA,keepB; // Clear of the ends (corners, switches and doors beside).
    WallClass cls;
    bool lower,upper,narrow,nearSpecial,nearDoor;
    int marks=0,allow=3; // marks on it, and how many its share of the budget allows
    float gap=6;         // the least space between two of its marks
};
struct MapThing { int x,y,angle,type,flags; };

float unitHash(uint32_t seed,uint32_t a,uint32_t b=0) {return (hash32(seed^a*2654435761u^b*0x9e3779b9u)&0xffffff)/16777216.0f;}
float cross2(float ax,float ay,float bx,float by) {return ax*by-ay*bx;}
// Distance from p to segment a-b and where along it (0..len).
float segDistance(float px,float py,float ax,float ay,float bx,float by,float &along) {
    float ex=bx-ax,ey=by-ay,l2=ex*ex+ey*ey;
    float t=l2>0?std::clamp(((px-ax)*ex+(py-ay)*ey)/l2,0.0f,1.0f):0;
    along=t*std::sqrt(l2);
    return std::hypot(px-ax-ex*t,py-ay-ey*t);
}

struct Builder {
    uint32_t seed;float scale,strength;
    std::vector<AutoDetailRecord> &out;
    std::vector<Span> spans;
    std::vector<std::vector<int>> bySide; // line*2+side -> spans
    std::vector<char> mover;
    std::vector<int> sectorMarks,sectorCap;
    struct Placed { int key;float x0,z0,x1,z1; };
    std::vector<Placed> placed;
    int counts[MK_KINDS]={},caps[MK_KINDS]={},glowing=0;
    float dens; // Chance multiplier: strength scale (to 1.5) times the marks' own density.
    std::map<std::pair<int,int>,uint32_t> usedShapes; // (wall, kind) -> variants used there
    int theme=ADM_TECH_BASE;
    // The map's mark budget (planBudget): about one mark per 320 units of
    // eligible wall in a clean base, up to 2.5 times that in pure hell.
    int totalCap=INT_MAX,total=0;float eligible=0,target=0;

    Builder(uint32_t s,float amount,float density,std::vector<AutoDetailRecord> &o):seed(s),out(o) {
        scale=std::clamp(amount/0.6f,0.0f,2.5f);
        strength=std::min(scale,1.0f);
        float d=std::clamp(density,0.0f,2.0f),c=std::min(scale,1.5f)*d;
        dens=std::min(scale,1.5f)*d;
        auto cap=[&](int kind,int base){caps[kind]=(int)std::lround(base*c);};
        cap(MK_SCRAPE,44);cap(MK_CLAW,30);cap(MK_SCUFF,44);cap(MK_BULLET,30);cap(MK_CRACK,32);cap(MK_RUST,32);cap(MK_BLOOD,12);
        cap(MK_TALLY,5);cap(MK_CHIP,30);cap(MK_DENT,22);
    }

    bool liquid(int s) const {return (size_t)s<sectorMist.size()&&sectorMist[s].liquid;}

    void findMovers() {
        mover.assign(numsectors,0);
        // Tags that lines move (not those that only change the light,
        // teleport or end the level); sectors that close or open by
        // themselves; anything moving right now.
        std::set<int> moved;
        for(int i=0;i<numlines;++i) {
            int sp=lines[i].special;
            switch(sp) {
            case 0:case 12:case 13:case 17:case 35:case 79:case 80:case 81:case 104:case 138:case 139: // light
            case 39:case 97:case 125:case 126:case 11:case 51:case 52:case 124:case 48: continue; // teleport, exit, scroll
            default: if(lines[i].tag)moved.insert(lines[i].tag);
            }
        }
        for(int i=0;i<numsectors;++i)
            if(moved.count(sectors[i].tag)||sectors[i].special==10||sectors[i].special==14||sectors[i].specialdata!=nullptr)mover[i]=1;
        // Manual doors and lifts: the sector behind a line with a special.
        for(int i=0;i<numlines;++i)if(lines[i].special&&lines[i].backsector)mover[lines[i].backsector-sectors]=1;
    }

    void findSpans() {
        bySide.assign((size_t)numlines*2,{});
        // Sector extents, for corridors.
        std::vector<std::array<float,4>> box(numsectors,{1e9f,1e9f,-1e9f,-1e9f});
        for(int i=0;i<numlines;++i) for(const sector_t *s:{lines[i].frontsector,lines[i].backsector}) {
            if(!s)continue;auto &b=box[s-sectors];
            for(const vertex_t *v:{lines[i].v1,lines[i].v2}) {
                float x=units(v->x),y=units(v->y);
                b[0]=std::min(b[0],x);b[1]=std::min(b[1],y);b[2]=std::max(b[2],x);b[3]=std::max(b[3],y);
            }
        }
        for(int i=0;i<numlines;++i) {
            const line_t &line=lines[i];
            if(line.special)continue;
            for(int side=0;side<2;++side) {
                if(line.sidenum[side]<0)continue;
                const side_t &sd=sides[line.sidenum[side]];
                int f=int(sd.sector-sectors);
                const sector_t *back=side?line.frontsector:line.backsector;
                if(mover[f]||liquid(f)||sd.sector->floorpic==skyflatnum)continue;
                if(back&&(mover[back-sectors]||liquid(int(back-sectors))))continue;
                float floor=units(sd.sector->floorheight),ceil=units(sd.sector->ceilingheight);
                if(ceil-floor<8)continue;
                Span s{};
                s.line=i;s.side=side;s.sector=f;
                s.ax=units((side?line.v2:line.v1)->x);s.ay=units((side?line.v2:line.v1)->y);
                s.bx=units((side?line.v1:line.v2)->x);s.by=units((side?line.v1:line.v2)->y);
                s.len=std::hypot(s.bx-s.ax,s.by-s.ay);
                if(s.len<24)continue;
                s.u0=std::floor(units(sd.textureoffset));
                auto &b=box[f];float w=b[2]-b[0],h=b[3]-b[1];
                s.narrow=std::min(w,h)<=136&&std::max(w,h)>=std::min(w,h)*1.8f;
                auto add=[&](int texture,float lo,float hi,bool lower,bool upper) {
                    if(hi-lo<8)return;
                    Span t=s;t.texture=texture;t.zlo=lo;t.zhi=hi;t.lower=lower;t.upper=upper;
                    t.cls=classify(texture);
                    if(!markable(t.cls))return;
                    bySide[(size_t)i*2+side].push_back((int)spans.size());
                    spans.push_back(t);
                };
                if(!back) add(sd.midtexture,floor,ceil,false,false);
                else {
                    float bf=units(back->floorheight),bc=units(back->ceilingheight);
                    bool sharedSky=sd.sector->ceilingpic==skyflatnum&&back->ceilingpic==skyflatnum;
                    if(bf>floor) add(sd.bottomtexture,floor,std::min(bf,ceil),true,false);
                    if(bc<ceil&&!sharedSky&&back->ceilingpic!=skyflatnum) add(sd.toptexture,std::max(bc,floor),ceil,false,true);
                }
            }
        }
        // Keep clear of what players look for: lines with specials (doors,
        // switches, lifts), door-like textures beside a wall's ends, and the
        // walls of the same texture near a special line (a secret door must
        // not stand out as the one clean wall, nor be marked out).
        struct Special { float ax,ay,bx,by;int tex[3];bool door; };
        std::vector<Special> specials;
        for(int i=0;i<numlines;++i) {
            const line_t &line=lines[i];
            bool special=line.special!=0;
            bool looks=false;int tex[3]={0,0,0};
            for(int side=0;side<2;++side) {
                if(line.sidenum[side]<0)continue;
                const side_t &sd=sides[line.sidenum[side]];
                for(int t:{sd.toptexture,sd.midtexture,sd.bottomtexture})if(t>0&&keepAway(classify(t)))looks=true;
                if(side==0){tex[0]=sd.toptexture;tex[1]=sd.midtexture;tex[2]=sd.bottomtexture;}
            }
            if(!special&&!looks)continue;
            specials.push_back({units(line.v1->x),units(line.v1->y),units(line.v2->x),units(line.v2->y),{tex[0],tex[1],tex[2]},line.backsector!=nullptr});
        }
        for(Span &s:spans) {
            s.keepA=s.keepB=4;
            for(const Special &p:specials) {
                float along;
                float mx=(p.ax+p.bx)*0.5f,my=(p.ay+p.by)*0.5f;
                float d=segDistance(mx,my,s.ax,s.ay,s.bx,s.by,along);
                float half=std::hypot(p.bx-p.ax,p.by-p.ay)*0.5f;
                if(d<128+half) {
                    s.nearSpecial=true;
                    if(p.door&&d<96+half)s.nearDoor=true;
                    for(int t:p.tex)if(t>0&&t==s.texture)s.texture=-1; // Same texture as a secret: leave it be.
                }
                // A shared end: 32 units clear along the wall.
                for(auto e:{std::make_pair(p.ax,p.ay),std::make_pair(p.bx,p.by)}) {
                    if(std::hypot(e.first-s.ax,e.second-s.ay)<1)s.keepA=std::max(s.keepA,32.0f);
                    if(std::hypot(e.first-s.bx,e.second-s.by)<1)s.keepB=std::max(s.keepB,32.0f);
                }
            }
        }
        sectorMarks.assign(numsectors,0);sectorCap.assign(numsectors,0);
        for(int i=0;i<numsectors;++i)sectorCap[i]=std::min(9,3+sectors[i].linecount/6);
    }

    // The map's theme from the shared corruption gradient (corruption.cpp),
    // by the mean over the walls' sectors, weighted by length.
    void findTheme(int) {
        float sum=0,all=0;
        for(const Span &s:spans){all+=s.len;sum+=s.len*sectorCorruption(s.sector);}
        float c=all>0?sum/all:0;
        theme=c>=0.6f?ADM_HELL:c>=0.25f?ADM_CORRUPTED:ADM_TECH_BASE;
    }
    bool hellTheme() const {return theme!=ADM_TECH_BASE;}
    bool hellTheme(int sector) const {return sectorCorruption(sector)>=0.25f;}

    // A mark at x0 (along the span from its start) and z0, w by h texels.
    // variant: the mark's shape and flags (world/wear.glsl), at most 255.
    bool place(int kind,Span &s,float x0,float z0,int w,int h,uint32_t own,float amount,bool fromTop=false,int variant=0) {
        if(counts[kind]>=caps[kind]||s.texture<0||s.marks>=std::min(3,s.allow)||total>=totalCap)return false;
        // Records the shader can trust: a small box of whole texels on the wall.
        if(w<1||h<1||w>96||h>96||variant<0||variant>255||!std::isfinite(x0)||!std::isfinite(z0))return false;
        if(sectorMarks[s.sector]>=sectorCap[s.sector])return false;
        x0=std::floor(x0);z0=std::floor(z0);
        if(x0<s.keepA||x0+w>s.len-s.keepB)return false;
        if(z0<s.zlo||z0+h>s.zhi-(fromTop?0:1))return false;
        int key=s.line*2+s.side;
        for(const Placed &p:placed)
            if(p.key==key&&((x0<p.x1+6&&x0+w>p.x0-6&&z0<p.z1+6&&z0+h>p.z0-6)||(x0<p.x1+s.gap&&x0+w>p.x0-s.gap)))return false;
        placed.push_back({key,x0,z0,x0+w,z0+h});
        usedShapes[{key,kind}]|=1u<<(variant&31);
        ++counts[kind];++s.marks;++sectorMarks[s.sector];++total;
        out.push_back({s.sector,{(float)kind,(float)key,s.u0+x0,z0},{(float)w,(float)h,(float)((own&0xffffu)|((uint32_t)variant<<16)),std::min(amount*strength,1.0f)}});
        return true;
    }
    // The budget, from the shared corruption gradient (corruption.cpp) and
    // the eligible wall length (spans below the ceiling joint, 32 units tall
    // or more): each wall
    // gets its share, len (1 + 1.5 C) / 320 times the marks amount, as a
    // whole number of marks (the fraction by hash), spaced apart along it,
    // so the marks spread over the map instead of clustering.
    void planBudget(float density) {
        float want=0;eligible=0;
        for(size_t i=0;i<spans.size();++i) {
            Span &s=spans[i];
            if(s.upper||s.texture<0||s.zhi-s.zlo<32){s.allow=0;continue;} // steps and ledges are not walls
            float share=s.len*(1+1.5f*sectorCorruption(s.sector))/320*density;
            eligible+=s.len;want+=share;
            s.allow=(int)std::floor(share+unitHash(seed^0x4f1bbcdcu,(uint32_t)i));
            s.gap=std::max(6.0f,0.3f*s.len/std::max(1,s.allow));
        }
        target=want;totalCap=(int)std::lround(want);
        // Kind caps follow the budget (the old fixed caps' mix, with slack),
        // and the passes roll more often: the walls' shares do the limiting.
        const int base[10]={44,30,44,30,32,32,12,5,30,22}; // MK_SCRAPE .. MK_DENT
        for(int k=0;k<10;++k)caps[MK_SCRAPE+k]=std::max(2,(int)std::lround(totalCap*base[k]/281.0f*1.6f));
        dens*=1.8f;
        // A big room may hold as many as its walls' shares add up to.
        std::vector<int> allowed(numsectors,0);
        for(const Span &sp:spans)allowed[sp.sector]+=sp.allow;
        for(int i=0;i<numsectors;++i)sectorCap[i]=std::max(sectorCap[i],allowed[i]);
    }
    // A shape not yet on this wall: the wanted one, else the next free of n.
    int freshShape(const Span &s,int kind,int shape,int n) {
        auto it=usedShapes.find({s.line*2+s.side,kind});
        uint32_t used=it==usedShapes.end()?0:it->second;
        for(int k=0;k<n;++k){int v=(shape+k)%n;if(!(used&(1u<<v)))return v;}
        return shape;
    }
    // Spans in an order of the map's own.
    std::vector<int> order(uint32_t salt) const {
        std::vector<int> o(spans.size());
        for(size_t i=0;i<o.size();++i)o[i]=(int)i;
        std::sort(o.begin(),o.end(),[&](int a,int b){return hash32((uint32_t)a*0x9e3779b9u^seed^salt)<hash32((uint32_t)b*0x9e3779b9u^seed^salt);});
        return o;
    }

    // The nearest wall spans to a point on their facing side, within reach.
    template<class F> void nearWalls(float x,float y,float reach,F &&f) {
        for(size_t i=0;i<spans.size();++i) {
            Span &s=spans[i];
            if(cross2(s.bx-s.ax,s.by-s.ay,x-s.ax,y-s.ay)>0)continue; // Behind it.
            float along,d=segDistance(x,y,s.ax,s.ay,s.bx,s.by,along);
            if(d<=reach)f(s,along,d);
        }
    }
    // The first wall a level shot from (x, y) at height z along (dx, dy)
    // meets within reach: its span, and where along it.
    Span *shoot(float x,float y,float z,float dx,float dy,float reach,float &along,float &dist) {
        float best=reach;int bestLine=-1,bestSide=0;
        for(int i=0;i<numlines;++i) {
            const line_t &line=lines[i];
            float ax=units(line.v1->x),ay=units(line.v1->y),ex=units(line.v2->x)-ax,ey=units(line.v2->y)-ay;
            float den=cross2(dx,dy,ex,ey);
            if(std::abs(den)<1e-6f)continue;
            float t=cross2(ax-x,ay-y,ex,ey)/den,u=cross2(ax-x,ay-y,dx,dy)/den;
            if(t<=1||t>=best||u<0||u>1)continue;
            int side=cross2(ex,ey,x-ax,y-ay)<=0?0:1;
            if(line.sidenum[side]<0)continue;
            bool blocks=!line.backsector||!line.frontsector;
            if(!blocks) {
                const sector_t *a=line.frontsector,*b=line.backsector;
                float lo=units(std::max(a->floorheight,b->floorheight)),hi=units(std::min(a->ceilingheight,b->ceilingheight));
                blocks=z<lo||z>hi;
            }
            if(!blocks)continue;
            best=t;bestLine=i;bestSide=side;
        }
        if(bestLine<0)return nullptr;
        dist=best;
        const line_t &line=lines[bestLine];
        float hx=x+dx*best,hy=y+dy*best;
        const vertex_t *a=bestSide?line.v2:line.v1;
        along=std::hypot(hx-units(a->x),hy-units(a->y));
        for(int i:bySide[(size_t)bestLine*2+bestSide]) if(z>=spans[i].zlo&&z<spans[i].zhi) return &spans[i];
        return nullptr;
    }
    bool seen(float x0,float y0,float z,float x1,float y1) {
        float d=std::hypot(x1-x0,y1-y0);
        if(d<1)return true;
        // Any line blocking at that height ends the sight.
        for(int i=0;i<numlines;++i) {
            const line_t &line=lines[i];
            float ax=units(line.v1->x),ay=units(line.v1->y),ex=units(line.v2->x)-ax,ey=units(line.v2->y)-ay;
            float dx=(x1-x0)/d,dy=(y1-y0)/d,den=cross2(dx,dy,ex,ey);
            if(std::abs(den)<1e-6f)continue;
            float t=cross2(ax-x0,ay-y0,ex,ey)/den,u=cross2(ax-x0,ay-y0,dx,dy)/den;
            if(t<=0||t>=d||u<0||u>1)continue;
            if(!line.backsector||!line.frontsector)return false;
            const sector_t *a=line.frontsector,*b=line.backsector;
            if(z<units(std::max(a->floorheight,b->floorheight))||z>units(std::min(a->ceilingheight,b->ceilingheight)))return false;
        }
        return true;
    }

    // --- The kinds -----------------------------------------------------
    // Scrapes, in seven shapes: by doors and lifts door-swing arcs, tool
    // sheens and parallel scrapes; elsewhere single gouges, chaotic
    // clusters, cross-hatching and zig-zags (more of those in hell).
    void scrapes() {
        for(int i:order(0x5c7a9e01u)) {
            Span &s=spans[i];
            if(!scrapeable(s.cls)||s.upper)continue;
            float chance=(s.nearSpecial?0.6f:0.09f)*std::min(s.len/128.0f,2.0f)*dens;
            uint32_t own=hash32(seed^(uint32_t)i*0x27d4eb2fu^0x1a2b3c4du);
            if(unitHash(own,1)>=chance)continue;
            float r=unitHash(own,6);int shape;
            if(s.nearSpecial) shape=r<0.25f?SC_ARC:r<0.45f?SC_SHEEN:r<0.75f?SC_PARALLEL:r<0.9f?SC_GOUGE:SC_HATCH;
            else if(hellTheme(s.sector)) shape=r<0.2f?SC_PARALLEL:r<0.4f?SC_GOUGE:r<0.65f?SC_CHAOS:r<0.8f?SC_HATCH:SC_ZIGZAG;
            else shape=r<0.3f?SC_PARALLEL:r<0.5f?SC_GOUGE:r<0.65f?SC_CHAOS:r<0.78f?SC_HATCH:r<0.88f?SC_ZIGZAG:SC_SHEEN;
            shape=freshShape(s,MK_SCRAPE,shape,7);
            float floor=units(sectors[s.sector].floorheight),u2=unitHash(own,2),u3=unitHash(own,3);
            int w,h;float z=floor+22+unitHash(own,5)*16;
            switch(shape) {
            case SC_GOUGE: w=24+(int)(u2*36);h=6+(int)(u3*5);break;
            case SC_CHAOS: w=10+(int)(u2*10);h=8+(int)(u3*7);break;
            case SC_HATCH: w=10+(int)(u2*10);h=10+(int)(u3*7);break;
            case SC_ARC: w=16+(int)(u2*18);h=10+(int)(u3*9);z=floor+2+unitHash(own,5)*10;break;
            case SC_ZIGZAG: w=14+(int)(u2*18);h=6+(int)(u3*7);break;
            case SC_SHEEN: w=28+(int)(u2*40);h=5+(int)(u3*3);break;
            default: w=12+(int)(u2*18);h=10+(int)(u3*8);
            }
            // Flags: 8 dark instead of bright, 16 deep (two texels), 32 rim below.
            int flags=(unitHash(own,7)<(hellTheme(s.sector)?0.5f:0.3f)?8:0)|(unitHash(own,8)<0.4f?16:0)|(unitHash(own,9)<0.5f?32:0);
            float x=s.keepA+unitHash(own,4)*std::max(s.len-s.keepA-s.keepB-w,0.0f);
            place(MK_SCRAPE,s,x,z,w,h,own,0.67f,false,shape|flags);
        }
        // Tally marks: rare, at eye height, groups of four struck through.
        for(int i:order(0x0ddba11u)) {
            Span &s=spans[i];
            if(s.upper||!(scrapeable(s.cls)||stoneish(s.cls)))continue;
            uint32_t own=hash32(seed^(uint32_t)i*0x2545f491u^0x7a11e5u);
            if(unitHash(own,1)>=0.02f*std::min(s.len/128.0f,2.0f)*dens)continue;
            int groups=1+(int)(unitHash(own,2)*2.99f),extra=(int)(unitHash(own,3)*4.99f)%4;
            int w=groups*12+extra*2+2,h=8+(int)(unitHash(own,4)*3);
            float floor=units(sectors[s.sector].floorheight);
            float x=s.keepA+unitHash(own,5)*std::max(s.len-s.keepA-s.keepB-w,0.0f);
            place(MK_TALLY,s,x,floor+44+unitHash(own,6)*14,w,h,own,0.67f,false,groups|(extra<<2)|(unitHash(own,7)<0.5f?16:0));
        }
    }
    // Chipped paint on painted plates and cement: patches of the lighter
    // (or darker) layer under it; dents where something heavy hit.
    void chipsAndDents() {
        for(int i:order(0x51ed270bu)) {
            Span &s=spans[i];
            if(!(s.cls.cls==ADC_TECH_PANEL||s.cls.cls==ADC_METAL||s.cls.cls==ADC_CRATE||s.cls.cls==ADC_CEMENT||s.cls.cls==ADC_SUPPORT_TRIM||s.cls.cls==ADC_WOOD))continue;
            uint32_t own=hash32(seed^(uint32_t)i*0x9e3779b1u^0x0c41b5u);
            if(unitHash(own,1)>=0.12f*std::min(s.len/128.0f,2.0f)*dens)continue;
            int w=8+(int)(unitHash(own,2)*16),h=6+(int)(unitHash(own,3)*12);
            float lo=s.zlo+6,hi=std::max(lo,s.zhi-h-6);
            float x=s.keepA+unitHash(own,4)*std::max(s.len-s.keepA-s.keepB-w,0.0f);
            place(MK_CHIP,s,x,lo+unitHash(own,5)*(hi-lo),w,h,own,0.67f,false,unitHash(own,6)<0.65f?1:0);
        }
        for(int i:order(0xde17u)) {
            Span &s=spans[i];
            if(s.upper||s.cls.cls==ADC_SKIN)continue;
            uint32_t own=hash32(seed^(uint32_t)i*0x7feb352du^0xd3e7u);
            if(unitHash(own,1)>=(s.nearSpecial?0.12f:0.05f)*std::min(s.len/128.0f,2.0f)*dens)continue;
            int shape=metalish(s.cls)||s.cls.cls==ADC_TECH_PANEL?(unitHash(own,2)<0.7f?0:1):(unitHash(own,2)<0.4f?0:1);
            shape=freshShape(s,MK_DENT,shape,2);
            int w=7+(int)(unitHash(own,3)*6),h=w;
            float floor=units(sectors[s.sector].floorheight);
            float x=s.keepA+unitHash(own,4)*std::max(s.len-s.keepA-s.keepB-w,0.0f);
            place(MK_DENT,s,x,floor+16+unitHash(own,5)*40,w,h,own,0.75f,false,shape|(unitHash(own,6)<0.5f?2:0));
        }
    }
    // A claw's variant: strokes - 2 (0-3, big monsters more), 4 torn out at
    // the end, 8 burned (hell walls), 16 rim on the left.
    int clawVariant(const Span &s,uint32_t own,bool big) {
        int strokes=big?2+(int)(unitHash(own,11)*1.99f):(int)(unitHash(own,11)*3.99f);
        bool burned=hellTheme(s.sector)&&hellish(s.cls)&&unitHash(own,12)<0.5f;
        return strokes|(unitHash(own,13)<0.35f?4:0)|(burned?8:0)|(unitHash(own,14)<0.5f?16:0);
    }
    // Claws: by monster starts with claws, then a few in hellish rooms.
    void claws(const std::vector<MapThing> &things) {
        for(const MapThing &t:things) {
            float chance;
            switch(t.type){case 3001:chance=0.3f;break;case 3002:case 58:chance=0.7f;break;case 3003:case 69:chance=0.8f;break;default:continue;}
            uint32_t own=hash32(seed^(uint32_t)(t.x*73856093)^(uint32_t)(t.y*19349663)^0x77c1a3e5u);
            if(unitHash(own,1)>=chance*dens)continue;
            Span *best=nullptr;float bestAlong=0,bestD=1e9f;
            nearWalls((float)t.x,(float)t.y,128,[&](Span &s,float along,float d){if(s.cls.cls!=ADC_SKIN&&!s.upper&&d<bestD){best=&s;bestD=d;bestAlong=along;}});
            if(!best)continue;
            int v=clawVariant(*best,own,t.type==3003||t.type==69);
            int strokes=2+(v&3),w=6+strokes*4+(int)(unitHash(own,2)*6),h=12+(int)(unitHash(own,3)*14);
            float floor=units(sectors[best->sector].floorheight);
            float x=bestAlong-w*0.5f+(unitHash(own,4)-0.5f)*24;
            x=std::clamp(x,best->keepA,std::max(best->keepA,best->len-best->keepB-w));
            place(MK_CLAW,*best,x,floor+(t.type==3001?28:34)+unitHash(own,5)*24,w,h,own,0.75f,false,v);
        }
        if(!hellTheme())return;
        int ambient=0;
        for(int i:order(0x3e1f00d5u)) {
            if(ambient>=(int)std::lround((theme==ADM_HELL?10:5)*dens))break;
            Span &s=spans[i];
            if(s.upper||s.cls.cls==ADC_SKIN||!(hellish(s.cls)||s.narrow)||!hellTheme(s.sector))continue;
            uint32_t own=hash32(seed^(uint32_t)i*0x85ebca6bu^0x0c1a3b77u);
            if(unitHash(own,1)>=0.12f)continue;
            int v=clawVariant(s,own,false);
            int strokes=2+(v&3),w=6+strokes*4+(int)(unitHash(own,2)*6),h=12+(int)(unitHash(own,3)*14);
            float floor=units(sectors[s.sector].floorheight);
            float x=s.keepA+unitHash(own,4)*std::max(s.len-s.keepA-s.keepB-w,0.0f);
            if(place(MK_CLAW,s,x,floor+30+unitHash(own,5)*28,w,h,own,0.67f,false,v))++ambient;
        }
    }
    void scuffs() {
        for(int i:order(0x2b7e1516u)) {
            Span &s=spans[i];
            if(s.upper||s.cls.cls==ADC_SKIN)continue;
            float floor=units(sectors[s.sector].floorheight);
            if(s.zlo>floor+0.5f)continue;
            float chance=(s.nearDoor?0.75f:s.narrow?0.5f:0.06f)*std::min(s.len/128.0f,2.0f)*dens;
            uint32_t own=hash32(seed^(uint32_t)i*0x165667b1u^0x5bd1e995u);
            if(unitHash(own,1)>=chance)continue;
            // 0 boot dashes, 1 a drag line along the foot of the wall, 2 heel arcs.
            float r=unitHash(own,5);
            int shape=freshShape(s,MK_SCUFF,r<0.55f?0:r<0.8f?1:2,3);
            int w=shape==1?40+(int)(unitHash(own,2)*56):16+(int)(unitHash(own,2)*32),h=shape==1?5:6+(int)(unitHash(own,3)*6);
            float x=s.keepA+unitHash(own,4)*std::max(s.len-s.keepA-s.keepB-w,0.0f);
            place(MK_SCUFF,s,x,floor,w,h,own,0.67f,false,shape);
        }
    }
    // Variant 1: a shotgun's wide spray of small pits; 2: a tight burst.
    void cluster(Span *s,float along,float z,uint32_t own,int variant=0) {
        if(!s||s->cls.cls==ADC_SKIN)return;
        int w=variant==1?26+(int)(unitHash(own,2)*16):variant==2?8+(int)(unitHash(own,2)*5):14+(int)(unitHash(own,2)*14);
        int h=variant==1?14+(int)(unitHash(own,3)*10):variant==2?7+(int)(unitHash(own,3)*4):10+(int)(unitHash(own,3)*8);
        place(MK_BULLET,*s,along-w*0.5f+(unitHash(own,4)-0.5f)*8,z-h*0.5f,w,h,own,1.0f,false,variant);
    }
    void bullets(const std::vector<MapThing> &things) {
        auto floorAt=[](int x,int y){return units(R_PointInSubsector((fixed_t)x*FRACUNIT,(fixed_t)y*FRACUNIT)->sector->floorheight);};
        std::vector<const MapThing*> shooters,players;
        for(const MapThing &t:things) {
            if(t.type==3004||t.type==9||t.type==65||t.type==84)shooters.push_back(&t);
            if(t.type==1)players.push_back(&t);
        }
        // Where hitscanners face: the wall they have been firing at.
        for(const MapThing *t:shooters) {
            uint32_t own=hash32(seed^(uint32_t)(t->x*73856093)^(uint32_t)(t->y*19349663)^0x4f1bbcdcu);
            if(unitHash(own,1)>=0.75f*dens)continue;
            float a=t->angle*(float)doomPi/180.0f+(unitHash(own,5)-0.5f)*0.3f;
            float z=floorAt(t->x,t->y)+32+unitHash(own,6)*16,along,dist;
            Span *s=shoot((float)t->x,(float)t->y,z,std::cos(a),std::sin(a),512,along,dist);
            if(s&&dist>48)cluster(s,along,z,own,t->type==9?1:unitHash(own,8)<0.3f?2:0);
        }
        // Behind the player's start, where a hitscanner sees it: its misses.
        for(const MapThing *p:players) {
            float pz=floorAt(p->x,p->y)+40;
            int n=0;
            for(const MapThing *t:shooters) {
                if(n>=2)break;
                float dx=(float)(p->x-t->x),dy=(float)(p->y-t->y),d=std::hypot(dx,dy);
                if(d<64||d>1024||!seen((float)t->x,(float)t->y,pz,(float)p->x,(float)p->y))continue;
                uint32_t own=hash32(seed^(uint32_t)(t->x*19349663)^(uint32_t)(p->y*83492791)^0x9b05688cu);
                float along,dist;
                Span *s=shoot((float)p->x,(float)p->y,pz,dx/d,dy/d,384,along,dist);
                if(s&&dist>32){cluster(s,along,pz-4+unitHash(own,7)*10,own,t->type==9?1:0);++n;}
            }
        }
        // By dead soldiers and players: a firefight.
        for(const MapThing &t:things) {
            if(t.type!=15&&t.type!=18&&t.type!=19)continue;
            uint32_t own=hash32(seed^(uint32_t)(t.x*73856093)^(uint32_t)(t.y*19349663)^0x2c1b3c6du);
            if(unitHash(own,1)>=0.5f)continue;
            Span *best=nullptr;float bestAlong=0,bestD=1e9f;
            nearWalls((float)t.x,(float)t.y,96,[&](Span &s,float along,float d){if(d<bestD){best=&s;bestD=d;bestAlong=along;}});
            if(best)cluster(best,bestAlong,units(sectors[best->sector].floorheight)+36+unitHash(own,6)*14,own,unitHash(own,8)<0.4f?2:0);
        }
    }
    void cracks() {
        // Hot rooms: beside lava.
        std::vector<char> hot(numsectors,0);
        for(int i=0;i<numlines;++i) {
            const line_t &l=lines[i];
            if(!l.frontsector||!l.backsector)continue;
            int f=int(l.frontsector-sectors),b=int(l.backsector-sectors);
            if((size_t)b<sectorMist.size()&&sectorMist[b].hot)hot[f]=1;
            if((size_t)f<sectorMist.size()&&sectorMist[f].hot)hot[b]=1;
        }
        int glowCap=(int)std::lround(5*std::min(scale,1.5f));
        for(int i:order(0x6a09e667u)) {
            Span &s=spans[i];
            if(!stoneish(s.cls)||s.len<128||s.zhi-s.zlo<40)continue;
            uint32_t own=hash32(seed^(uint32_t)i*0xc2b2ae35u^0x3c6ef372u);
            if(unitHash(own,1)>=0.45f*std::min(s.len/512.0f,1.5f)*dens)continue;
            int w=20+(int)(unitHash(own,2)*24),h=24+(int)(unitHash(own,3)*32);
            h=std::min(h,(int)(s.zhi-s.zlo)-2);
            // From a corner of the wall: its top or its foot, at either end.
            bool top=unitHash(own,4)<0.6f,right=unitHash(own,5)<0.5f;
            float x=right?s.len-s.keepB-w:s.keepA,z=top?s.zhi-h:s.zlo;
            bool glow=hellTheme(s.sector)&&hot[s.sector]&&glowing<glowCap&&sectors[s.sector].lightlevel>=96&&
                      (s.cls.cls==ADC_HELL_STONE||s.cls.cls==ADC_ROCK||s.cls.cls==ADC_MARBLE)&&unitHash(own,6)<0.5f;
            uint32_t bits=(own&0xfff0u)|(top?1u:0u)|(right?2u:0u)|(glow?4u:0u);
            if(place(MK_CRACK,s,x,z,w,h,bits,0.8f,top)&&glow)++glowing;
        }
    }
    void rust() {
        for(int i:order(0xbb67ae85u)) {
            Span &s=spans[i];
            bool metal=metalish(s.cls);
            // Metal walls and ledges; stone under a metal ledge stains with water.
            if(!metal&&!(s.lower&&stoneish(s.cls)))continue;
            float chance=(s.lower?0.4f:0.18f)*std::min(s.len/128.0f,2.0f)*dens;
            uint32_t own=hash32(seed^(uint32_t)i*0x27d4eb2fu^0x7f4a7c15u);
            if(unitHash(own,1)>=chance)continue;
            int w=8+(int)(unitHash(own,2)*20),h=std::min(10+(int)(unitHash(own,3)*30),(int)(s.zhi-s.zlo)-1);
            if(h<6)continue;
            float x=s.keepA+unitHash(own,4)*std::max(s.len-s.keepA-s.keepB-w,0.0f);
            place(MK_RUST,s,x,s.zhi-h,w,h,own,metal?0.8f:-0.6f,true);
        }
    }
    void blood(const std::vector<MapThing> &things) {
        for(const MapThing &t:things) {
            if(t.type!=10&&t.type!=12&&t.type!=15&&t.type!=18&&t.type!=19&&t.type!=24)continue;
            uint32_t own=hash32(seed^(uint32_t)(t.x*73856093)^(uint32_t)(t.y*19349663)^0x1b873593u);
            if(unitHash(own,1)>=0.45f*dens)continue;
            Span *best=nullptr;float bestAlong=0,bestD=1e9f;
            nearWalls((float)t.x,(float)t.y,56,[&](Span &s,float along,float d){if(d<bestD&&!s.upper&&s.cls.cls!=ADC_SKIN){best=&s;bestD=d;bestAlong=along;}});
            if(!best)continue;
            float floor=units(sectors[best->sector].floorheight);
            bool drag=unitHash(own,2)<0.4f;
            int w=drag?24+(int)(unitHash(own,3)*24):8+(int)(unitHash(own,3)*4),h=drag?6:20+(int)(unitHash(own,4)*14);
            float z=drag?floor+2:floor+24+unitHash(own,5)*14;
            place(MK_BLOOD,*best,bestAlong-w*0.5f,z,w,h,(own&0xfffeu)|(drag?1u:0u),0.8f);
        }
    }
};

// A texture the dirt leaves alone: doors, switches, signs, lights, screens,
// fire, sky, see-through and animated artwork.
bool cleanTexture(const WallClass &c) {
    const unsigned noBits=ADT_ANIMATED|ADT_MASKED|ADT_READABLE|ADT_EMISSIVE|ADT_SCREENS|ADT_SMALL_LIGHTS|ADT_NEVER_VISIBLE|ADT_BLOOD_FLOW|ADT_SLIME_DRIP;
    return keepAway(c)||c.cls==ADC_FIRE_WALL||c.cls==ADC_SKY||c.cls==ADC_GRATE||c.cls==ADC_LIFT_STEP||(c.bits&noBits);
}
std::vector<MapThing> mapThingsOf(int lump) {
    std::vector<MapThing> out;
    if(lump<0)return out;
    int length=W_LumpLength(lump+ML_THINGS);
    const unsigned char *data=(const unsigned char*)W_CacheLumpNum(lump+ML_THINGS,PU_CACHE);
    for(int i=0;i+10<=length;i+=10) {
        auto s=[&](int o){return (int)(short)(data[i+o]|data[i+o+1]<<8);};
        MapThing t{s(0),s(2),s(4),s(6),s(8)};
        if(t.flags&16)continue; // Multiplayer only.
        out.push_back(t);
    }
    return out;
}
} // namespace

// The dirt field's context per sector (world/wear.glsl dirtContext): level
// (the setting, stronger the more corrupted), theme (tech, corrupted, hell)
// from the shared corruption gradient (corruption.cpp), traffic from the special lines on its
// edge, damp and heat from liquids beside it, a liquid floor, the map seed;
// and kind 20 records for the wall sides the dirt leaves alone.
void autoDetailDirt(uint32_t seed,int lump,float level,std::vector<float> &codes,std::vector<AutoDetailRecord> &out) {
    codes.assign(std::max(numsectors,0),0.0f);
    if(level<=0||numsectors<=0)return;
    std::vector<AutoDetailRecord> none;
    Builder b(seed,0.6f,1.0f,none);
    b.findMovers();b.findSpans();
    std::vector<int> traffic(numsectors,0);
    std::vector<char> damp(numsectors,0),hot(numsectors,0);
    auto liquid=[](int s){return (size_t)s<sectorMist.size()&&sectorMist[s].liquid;};
    auto heat=[](int s){return (size_t)s<sectorMist.size()&&sectorMist[s].hot;};
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        float len=units(std::abs(line.dx))+units(std::abs(line.dy));
        int sp=line.special;
        bool moves=sp&&!(sp==12||sp==13||sp==17||sp==35||sp==79||sp==80||sp==81||sp==104||sp==138||sp==139||sp==48);
        for(int side=0;side<2;++side) {
            if(line.sidenum[side]<0)continue;
            const side_t &sd=sides[line.sidenum[side]];
            int s=int(sd.sector-sectors);
            const sector_t *back=side?line.frontsector:line.backsector;
            if(moves)++traffic[s];
            if(back) {int o=int(back-sectors);if(liquid(o)){if(heat(o))hot[s]=1;else damp[s]=1;}}
            bool clean=sp!=0;
            for(int t:{sd.toptexture,sd.midtexture,sd.bottomtexture}) {
                if(t<=0)continue;
                WallClass c=classify(t);
                if(cleanTexture(c))clean=true;
            }
            if(clean)out.push_back({s,{20.0f,(float)(i*2+side),0,0},{0,0,0,0}});
        }
    }
    int themes[3]={},damps=0,hots=0,busy=0;
    size_t cleanSides=0;
    for(const AutoDetailRecord &r:out)cleanSides+=r.a[0]==20.0f;
    for(int s=0;s<numsectors;++s) {
        float corruption=sectorCorruption(s);
        int theme=corruption>=0.6f?2:corruption>=0.25f?1:0;
        if(liquid(s)){if(heat(s))hot[s]=1;else damp[s]=1;}
        float l=std::clamp(level*(1+0.7f*corruption),0.0f,2.55f);
        uint32_t code=((seed&511u)<<15)|((uint32_t)std::min(traffic[s],3)<<13)|((uint32_t)hot[s]<<12)|((uint32_t)damp[s]<<11)|
                      ((uint32_t)liquid(s)<<10)|((uint32_t)theme<<8)|(uint32_t)std::lround(l*100);
        codes[s]=(float)code;
        ++themes[theme];damps+=damp[s];hots+=hot[s];busy+=traffic[s]>0;
    }
    fprintf(stderr,"3D autodetail: dirt level %.2f; sectors tech %d, corrupted %d, hell %d; damp %d, hot %d, with traffic %d; %zu clean wall sides.\n",
            level,themes[0],themes[1],themes[2],damps,hots,busy,cleanSides);
}
void autoDetailWallMarks(uint32_t seed,int lump,float amount,float density,std::vector<AutoDetailRecord> &out) {
    if(numlines<=0||numsectors<=0)return;
    size_t before=out.size();
    Builder b(seed,amount,density,out);
    b.findMovers();
    b.findSpans();
    b.findTheme(lump);
    b.planBudget(std::clamp(density,0.0f,2.0f));
    std::vector<MapThing> things=mapThingsOf(lump);
    // Context first (it has the stronger claim on the caps), then the rest.
    b.blood(things);
    b.bullets(things);
    b.claws(things);
    b.cracks();
    b.scrapes();
    b.chipsAndDents();
    b.scuffs();
    b.rust();
    // Walls still short of their share: the plain passes again, rolling more
    // often, until the budget is nearly spent.
    for(int round=0;round<4&&b.total<b.totalCap*0.92f;++round) {
        b.dens*=1.7f;
        b.scrapes();b.cracks();b.chipsAndDents();b.rust();b.scuffs();
    }
    static const char *themes[]={"tech","corrupted","hell","flesh","stone"};
    fprintf(stderr,"3D autodetail: wall mark budget %d (%.2f per 10 m of %.0f u eligible wall), placed %zu = %.2f per 10 m.\n",
            b.totalCap,b.eligible>0?b.target*320/b.eligible:0.0f,b.eligible,out.size()-before,b.eligible>0?(out.size()-before)*320/b.eligible:0.0f);
    fprintf(stderr,"3D autodetail: %zu wall marks (%s; scrapes %d, claws %d, scuffs %d, bullets %d, cracks %d (%d glowing), rust %d, blood %d, tally %d, chips %d, dents %d) on %zu walls.\n",
            out.size()-before,themes[b.theme],b.counts[MK_SCRAPE],b.counts[MK_CLAW],b.counts[MK_SCUFF],b.counts[MK_BULLET],
            b.counts[MK_CRACK],b.glowing,b.counts[MK_RUST],b.counts[MK_BLOOD],b.counts[MK_TALLY],b.counts[MK_CHIP],b.counts[MK_DENT],b.spans.size());
}
} // namespace doom3d
