/* [personal] Corruption gradient: how far hell has eaten into each sector
   (0 clean UAC base .. 1 pure hell), and what kind of hell it is (stone and
   fire, or flesh). Every generator (dirt, marks, cards, props, infrastructure,
   flesh growth, bile pools) reads it through sectorCorruption() and
   sectorHellKind(), so the "infection" reads consistently across a level.

   The formula (docs/spinavost-napady.md, chapter 3), from map data only
   (THINGS, LINEDEFS, SIDEDEFS, SECTORS and the texture classes of
   corruption_classes.inc), so it is the same every time and after a load:

     sources   hellish walls and flats (strength per texture: flesh 1.0,
               pentagram 0.9, fire 0.8, blood 0.7, sacred reliefs 0.7, lava
               0.6, hell stone 0.6, transition textures 0.3-0.45), hell
               decorations (evil eye, skull columns, impaled and hanging
               bodies, candelabra) and teleporters (lines and exits).
     field(s)  = max over sources j of src_j / (1 + (d/R)^2), d along the
               sector graph (Dijkstra over two-sided lines through the line
               midpoints, door sectors x1.5); R 160 (E1) .. 320 (E4).
     local(s)  = max(h, 0.8 t): hell share and transition share of the
               sector's walls (length x height) and flats (area).
     war(s)    = 0.5 gore + 0.3 monsters (things within 256 / 384, by kind).
     depth(s)  = 0.15 p + 0.10 x: graph distance from the start (0..1), and
               nearness to the exit (lines 11/51/52/124, sector special 11).
     raw(s)    = E + (1-E) k max(local, field)
                 + (1 - 0.6 E) (0.2 war + depth + 0.15 secret)
               E (episode base) E1 .05, E2 .30, E3 .75, E4 .60; Doom II
               MAP01-11 .10, 12-20 .45, 21-30 .75; k E1 .5, E2 1, E3 .6,
               E4 .9. (1 - 0.6 E) keeps E3 from saturating at 1 everywhere.
     C(s)      = max(0.8 C0, two passes of diffusion over shared lines).
     E1        C <= 0.35, rising to 0.7 within 320 units of a teleporter;
               E1M8 (the gate to hell) has no cap, base .12 and k .8.

   Kind (0 stone/fire, 1 flesh): each sector belongs to the source that gave
   its field; the region turns flesh when a hash of that source falls under
   prior + 0.6 flesh share of the source + 0.25 flesh share of the sector's
   own hell + 0.3 gore (prior E1 0, E2 .3, E3 .3, E4 .45), so flesh and stone
   come in regions; a sector with mostly flesh (or mostly fire) walls of its
   own keeps its own kind.

   Debug: -corruptiondebug or the corruption_debug option, together with
   auto_detail_debug, lists every sector on stderr and paints the floors by
   value (green 0, yellow 0.5, red 1; stripes stone, dots flesh) with an
   arrow toward the source. One summary line per level always. */
#include "internal.h"
#include <mutex>

namespace doom3d {
namespace {
#include "corruption_classes.inc"

struct Info {
    float c=0,c0=0,local=0,field=0,war=0,progress=0,exit=0,meat=0;
    int origin=-1;bool flesh=false,secret=false;
    float cx=0,cy=0,teleport=1e9f;
};
std::vector<Info> info;
struct Source { float x=0,y=0,strength=0,flesh=0; };
std::vector<Source> sources; // per sector (strength 0: not a source)
float falloffRadius=192;
std::atomic<unsigned> builtLevel{~0u};
std::mutex buildMutex;

const CorruptionClass *findClass(const CorruptionClass *table,size_t count,const char *name) {
    size_t lo=0,hi=count;
    while(lo<hi){size_t mid=(lo+hi)/2;int c=strcmp(table[mid].name,name);if(c==0)return &table[mid];if(c<0)lo=mid+1;else hi=mid;}
    return nullptr;
}
bool prefixed(const char *name,std::initializer_list<const char*> prefixes) {
    for(const char *p:prefixes)if(strncmp(name,p,strlen(p))==0)return true;
    return false;
}
// A wall texture's class; names outside the Ultimate Doom table (Doom II,
// PWADs) by prefix.
CorruptionClass wallClass(int texture) {
    if(texture<=0||texture>=numtextures)return {"",0,0};
    char name[9]={};R_TextureName(texture,name);
    if(const CorruptionClass *c=findClass(corruptionTextures,std::size(corruptionTextures),name))return *c;
    if(prefixed(name,{"SKIN","SK_","SP_FACE","SKSNAKE","SKSPINE","BFALL"}))return {"",90,CF_FLESH};
    if(prefixed(name,{"FIRE"}))return {"",80,CF_FIRE};
    if(prefixed(name,{"ROCKRED","SP_HOT"}))return {"",70,CF_FIRE};
    if(prefixed(name,{"GSTONE","GSTVINE","MARBFAC","MARBLE","REDWALL","WOODGARG"}))return {"",60,0};
    if(prefixed(name,{"SFALL","SLADRIP"}))return {"",30,CF_TRANSITION};
    return {"",0,0};
}
// The flat's base name (not its animation frame).
CorruptionClass flatClass(int pic) {
    if(pic<0||pic>=numflats||pic==skyflatnum)return {"",0,0};
    char name[9]={};memcpy(name,lumpinfo[firstflat+pic].name,8);
    if(const CorruptionClass *c=findClass(corruptionFlats,std::size(corruptionFlats),name))return *c;
    if(prefixed(name,{"RROCK05","RROCK06","RROCK07","RROCK08"}))return {"",60,CF_FIRE|CF_LIQUID};
    if(prefixed(name,{"BLOOD"}))return {"",70,CF_FLESH|CF_LIQUID};
    if(prefixed(name,{"LAVA"}))return {"",60,CF_FIRE|CF_LIQUID};
    if(prefixed(name,{"SFLR"}))return {"",100,CF_FLESH};
    if(prefixed(name,{"RROCK"}))return {"",40,0};
    return {"",0,0};
}
// Hell decorations: corruption strength and whether they are flesh.
float thingSource(int type,bool &flesh) {
    flesh=false;
    switch(type) {
    case 25:case 26:flesh=true;return 0.5f;                       // impaled bodies
    case 27:case 28:case 29:return 0.5f;                          // skull on a pole, skull kebab, skull pile
    case 41:case 42:return 0.6f;                                  // evil eye, floating skull rock
    case 36:flesh=true;return 0.6f;                               // column with a beating heart
    case 49:case 50:case 51:case 52:case 53:case 59:case 60:case 61:case 62:case 63:
    case 73:case 74:case 75:case 76:case 77:case 78:flesh=true;return 0.5f; // hanging bodies
    case 35:return 0.4f;                                          // candelabra
    case 34:return 0.25f;                                         // candle
    default:return 0;
    }
}
float goreWeight(int type) {
    switch(type) {
    case 10:case 12:case 24:case 79:case 80:case 81:return 1.0f;  // bloody mess, pools of guts and blood
    case 15:case 18:case 19:case 20:case 21:case 22:case 23:return 0.7f; // corpses
    case 25:case 26:case 49:case 50:case 51:case 52:case 53:case 59:case 60:case 61:case 62:case 63:
    case 73:case 74:case 75:case 76:case 77:case 78:return 1.0f;  // impaled and hanging bodies
    case 27:case 28:case 29:return 0.6f;
    default:return 0;
    }
}
float monsterWeight(int type) {
    switch(type) {
    case 3004:case 84:return 0.2f;case 9:return 0.25f;case 65:return 0.3f;case 3001:return 0.4f;case 3006:return 0.5f;
    case 3002:case 58:case 68:return 0.6f;case 3005:case 66:case 67:return 0.7f;case 69:case 71:return 0.8f;
    case 3003:case 16:case 7:case 64:return 1.0f;
    default:return 0;
    }
}
bool teleportLine(int special) {
    switch(special){case 39:case 97:case 125:case 126:case 174:case 195:case 207:case 208:case 209:case 210:return true;default:return false;}
}
bool exitLine(int special) {return special==11||special==51||special==52||special==124||special==197||special==198;}

int mapLump() {
    char name[9];
    if(gamemode==commercial)snprintf(name,sizeof(name),"MAP%02d",gamemap);
    else snprintf(name,sizeof(name),"E%dM%d",gameepisode,gamemap);
    return W_CheckNumForName(name);
}
uint32_t mapSeed(int lump) {
    uint32_t h=2166136261u;
    if(lump<0)return hash32((uint32_t)gameepisode*7919u+(uint32_t)gamemap*104729u);
    for(int part:{ML_THINGS,ML_LINEDEFS,ML_SIDEDEFS,ML_VERTEXES,ML_SECTORS}) {
        int length=W_LumpLength(lump+part);
        const unsigned char *p=length>0?(const unsigned char*)W_CacheLumpNum(lump+part,PU_CACHE):nullptr;
        for(int i=0;i<length;++i){h^=p[i];h*=16777619u;}
    }
    return h;
}
struct MapThing { int x,y,type; };
std::vector<MapThing> mapThings(int lump) {
    std::vector<MapThing> out;
    if(lump<0)return out;
    int length=W_LumpLength(lump+ML_THINGS);
    const unsigned char *data=(const unsigned char*)W_CacheLumpNum(lump+ML_THINGS,PU_CACHE);
    for(int i=0;i+10<=length;i+=10) {
        auto s=[&](int o){return (int)(short)(data[i+o]|data[i+o+1]<<8);};
        if(s(8)&16)continue; // multiplayer only
        out.push_back({s(0),s(2),s(6)});
    }
    return out;
}
int sectorAtPoint(float x,float y) {return int(R_PointInSubsector((fixed_t)(x*FRACUNIT),(fixed_t)(y*FRACUNIT))->sector-sectors);}

struct Episode { float base,k,radius,prior;bool e1cap; };
Episode episode() {
    if(gamemode==commercial) {
        if(gamemap<=11)return {0.10f,0.6f,160,0.1f,false};
        if(gamemap<=20)return {0.45f,0.9f,320,0.4f,false};
        return {0.75f,0.6f,256,0.3f,false};
    }
    switch(gameepisode) {
    case 1:return gamemap==8?Episode{0.12f,0.8f,192,0.0f,false}:Episode{0.05f,0.5f,160,0.0f,true};
    case 2:return {0.30f,1.0f,192,0.3f,false};
    case 3:return {0.75f,0.6f,256,0.3f,false};
    default:return {0.60f,0.9f,320,0.45f,false};
    }
}
float smoothstep(float a,float b,float x) {float t=std::clamp((x-a)/(b-a),0.0f,1.0f);return t*t*(3-2*t);}

struct Link { int to;float mx,my,length; };
// Multi-source Dijkstra over the sector graph: distance and nearest source.
void dijkstra(const std::vector<std::vector<Link>> &graph,const std::vector<char> &door,const std::vector<int> &starts,
              std::vector<float> &dist,std::vector<int> *origin) {
    int n=(int)graph.size();
    dist.assign(n,1e9f);if(origin)origin->assign(n,-1);
    using Item=std::pair<float,int>;
    std::priority_queue<Item,std::vector<Item>,std::greater<Item>> queue;
    for(int s:starts){if(dist[s]>0){dist[s]=0;if(origin)(*origin)[s]=s;queue.push({0.0f,s});}}
    while(!queue.empty()) {
        auto [d,s]=queue.top();queue.pop();
        if(d>dist[s])continue;
        for(const Link &l:graph[s]) {
            float w=std::hypot(l.mx-info[s].cx,l.my-info[s].cy)+std::hypot(l.mx-info[l.to].cx,l.my-info[l.to].cy);
            if(door[s]||door[l.to])w*=1.5f;
            float nd=d+std::max(w,1.0f);
            if(nd<dist[l.to]||(nd==dist[l.to]&&origin&&(*origin)[s]<(*origin)[l.to])) {
                bool better=nd<dist[l.to];
                dist[l.to]=nd;if(origin)(*origin)[l.to]=(*origin)[s];
                if(better)queue.push({nd,l.to});
            }
        }
    }
}

bool debugRequested() {
    static const bool flag=M_CheckParm((char*)"-corruptiondebug")!=0;
    return flag||settings.corruptionDebug!=0;
}

void build() {
    const int n=numsectors;
    info.assign(std::max(n,0),{});sources.assign(std::max(n,0),{});
    if(n<=0)return;
    const Episode ep=episode();
    falloffRadius=ep.radius;
    const int lump=mapLump();
    const uint32_t seed=mapSeed(lump);
    auto falloff=[&](float d){float q=d/ep.radius;return 1/(1+q*q);};

    // ---- Sector shapes: centre (length-weighted line midpoints), bounds.
    std::vector<std::array<float,4>> box(n,{1e9f,1e9f,-1e9f,-1e9f});
    std::vector<float> wsum(n,0);
    for(int i=0;i<numlines;++i) {
        const line_t &l=lines[i];
        float x1=units(l.v1->x),y1=units(l.v1->y),x2=units(l.v2->x),y2=units(l.v2->y),len=std::hypot(x2-x1,y2-y1);
        for(const sector_t *sec:{l.frontsector,l.backsector}) {
            if(!sec)continue;
            int s=int(sec-sectors);
            info[s].cx+=(x1+x2)*0.5f*len;info[s].cy+=(y1+y2)*0.5f*len;wsum[s]+=len;
            auto &b=box[s];b[0]=std::min({b[0],x1,x2});b[1]=std::min({b[1],y1,y2});b[2]=std::max({b[2],x1,x2});b[3]=std::max({b[3],y1,y2});
        }
    }
    for(int s=0;s<n;++s)if(wsum[s]>0){info[s].cx/=wsum[s];info[s].cy/=wsum[s];}else box[s]={0,0,0,0};

    // ---- Composition: hell and transition shares, flesh vs stone, sources.
    std::vector<float> total(n,0),hell(n,0),trans(n,0),fleshW(n,0),stoneW(n,0),hot(n,0);
    std::vector<float> srcX(n,0),srcY(n,0),srcW(n,0),srcMax(n,0);
    auto add=[&](int s,const CorruptionClass &c,float weight,float x,float y) {
        total[s]+=weight;
        if(!c.strength)return;
        float str=c.strength/100.0f;
        if(c.flags&CF_TRANSITION)trans[s]+=weight;
        else hell[s]+=weight*std::min(1.0f,str/0.6f);
        if(c.flags&CF_FLESH)fleshW[s]+=weight*str;
        else if(c.flags&CF_TRANSITION){fleshW[s]+=weight*str*0.5f;stoneW[s]+=weight*str*0.5f;}
        else stoneW[s]+=weight*str;
        if(c.flags&CF_FIRE)hot[s]+=weight;
        srcMax[s]=std::max(srcMax[s],str);
        srcX[s]+=x*weight*str;srcY[s]+=y*weight*str;srcW[s]+=weight*str;
    };
    std::vector<char> teleportSector(n,0),exitSector(n,0);
    for(int i=0;i<numlines;++i) {
        const line_t &l=lines[i];
        float x1=units(l.v1->x),y1=units(l.v1->y),x2=units(l.v2->x),y2=units(l.v2->y),len=std::hypot(x2-x1,y2-y1);
        float mx=(x1+x2)*0.5f,my=(y1+y2)*0.5f;
        if(teleportLine(l.special)){if(l.frontsector)teleportSector[l.frontsector-sectors]=1;if(l.backsector)teleportSector[l.backsector-sectors]=1;}
        if(exitLine(l.special)&&l.frontsector)exitSector[l.frontsector-sectors]=1;
        if(len<1)continue;
        for(int side=0;side<2;++side) {
            if(l.sidenum[side]<0)continue;
            const side_t &sd=sides[l.sidenum[side]];
            const sector_t *front=sd.sector,*back=side?l.frontsector:l.backsector;
            int s=int(front-sectors);
            float f0=units(front->floorheight),c0=units(front->ceilingheight);
            if(!back||back==front){add(s,wallClass(sd.midtexture),len*std::clamp(c0-f0,8.0f,256.0f),mx,my);continue;}
            float bf=units(back->floorheight),bc=units(back->ceilingheight);
            if(bc<c0&&!(front->ceilingpic==skyflatnum&&back->ceilingpic==skyflatnum))
                add(s,wallClass(sd.toptexture),len*std::clamp(c0-std::max(bc,f0),8.0f,256.0f),mx,my);
            if(bf>f0)add(s,wallClass(sd.bottomtexture),len*std::clamp(std::min(bf,c0)-f0,8.0f,256.0f),mx,my);
            if(sd.midtexture>0)add(s,wallClass(sd.midtexture),len*std::clamp(std::min(c0,bc)-std::max(f0,bf),0.0f,64.0f),mx,my);
        }
    }
    std::vector<char> door(n,0);
    for(int s=0;s<n;++s) {
        const sector_t &sec=sectors[s];
        const auto &b=box[s];
        float area=std::min((b[2]-b[0])*(b[3]-b[1])*0.75f,384.0f*384.0f);
        add(s,flatClass(sec.floorpic),area,info[s].cx,info[s].cy);
        if(sec.ceilingpic!=skyflatnum)add(s,flatClass(sec.ceilingpic),area,info[s].cx,info[s].cy);
        else total[s]+=area;
        if(flatClass(sec.floorpic).flags&CF_TELEPORT)teleportSector[s]=1;
        door[s]=sec.ceilingheight<=sec.floorheight;
        info[s].secret=sec.special==9;
        if(sec.special==11)exitSector[s]=1; // E1M8: the level ends in this room
    }
    // Things: decorations as sources, gore and monster pressure.
    auto things=mapThings(lump);
    std::vector<float> gore(n,0),monsters(n,0);
    int playerStart=-1;
    auto boxDistance=[&](int s,float x,float y){const auto &b=box[s];float dx=std::max({b[0]-x,0.0f,x-b[2]}),dy=std::max({b[1]-y,0.0f,y-b[3]});return std::hypot(dx,dy);};
    std::vector<float> thingFlesh(n,0),thingStone(n,0);
    for(const MapThing &t:things) {
        float x=(float)t.x,y=(float)t.y;
        int s=sectorAtPoint(x,y);
        if(s<0||s>=n)continue;
        if(t.type==1)playerStart=s;
        if(t.type==14)teleportSector[s]=1;
        bool flesh;float str=thingSource(t.type,flesh);
        if(str>0) {
            srcMax[s]=std::max(srcMax[s],str);
            float w=96*96*str;
            srcX[s]+=x*w;srcY[s]+=y*w;srcW[s]+=w;
            (flesh?thingFlesh:thingStone)[s]+=str;
        }
        float g=goreWeight(t.type),m=monsterWeight(t.type);
        if(g<=0&&m<=0)continue;
        for(int o=0;o<n;++o) {
            float d=boxDistance(o,x,y);
            if(g>0&&d<256)gore[o]+=g*(1-d/256);
            if(m>0&&d<384)monsters[o]+=m*(1-d/384);
        }
    }
    // Teleporters: a pentagram-like source on the pad and at the exit.
    for(int s=0;s<n;++s)if(teleportSector[s]&&srcMax[s]<0.8f) {
        srcMax[s]=std::max(srcMax[s],0.8f);
        float w=64*64;srcX[s]+=info[s].cx*w;srcY[s]+=info[s].cy*w;srcW[s]+=w;thingStone[s]+=0.8f;
    }
    for(int s=0;s<n;++s) {
        float h=total[s]>0?hell[s]/total[s]:0,t=total[s]>0?trans[s]/total[s]:0;
        info[s].local=std::max(h,0.8f*t);
        if(srcMax[s]>0) {
            Source &src=sources[s];
            // A lone hellish texture in a big clean room radiates less.
            float coverage=std::clamp((h+t)/0.35f,0.0f,1.0f);
            bool thingOnly=fleshW[s]+stoneW[s]<=0;
            src.strength=srcMax[s]*(thingOnly?1.0f:0.6f+0.4f*coverage);
            src.x=srcW[s]>0?srcX[s]/srcW[s]:info[s].cx;src.y=srcW[s]>0?srcY[s]/srcW[s]:info[s].cy;
            float fl=fleshW[s]/std::max(1.0f,total[s])*8+thingFlesh[s],st=stoneW[s]/std::max(1.0f,total[s])*8+thingStone[s];
            src.flesh=fl+st>0?fl/(fl+st):0;
        }
    }

    // ---- The sector graph.
    std::vector<std::vector<Link>> graph(n);
    {
        std::map<std::pair<int,int>,Link> best;
        for(int i=0;i<numlines;++i) {
            const line_t &l=lines[i];
            if(!l.frontsector||!l.backsector||l.frontsector==l.backsector)continue;
            int a=int(l.frontsector-sectors),b=int(l.backsector-sectors);
            float x1=units(l.v1->x),y1=units(l.v1->y),x2=units(l.v2->x),y2=units(l.v2->y),len=std::hypot(x2-x1,y2-y1);
            auto key=std::make_pair(std::min(a,b),std::max(a,b));
            auto found=best.find(key);
            if(found==best.end()||len>found->second.length)best[key]={0,(x1+x2)*0.5f,(y1+y2)*0.5f,len};
        }
        for(const auto &[key,link]:best) {
            Link l=link;l.to=key.second;graph[key.first].push_back(l);
            l.to=key.first;graph[key.second].push_back(l);
        }
    }
    // Total shared line length per pair, for the diffusion weights.
    std::vector<std::vector<std::pair<int,float>>> shared(n);
    {
        std::map<std::pair<int,int>,float> lengths;
        for(int i=0;i<numlines;++i) {
            const line_t &l=lines[i];
            if(!l.frontsector||!l.backsector||l.frontsector==l.backsector)continue;
            int a=int(l.frontsector-sectors),b=int(l.backsector-sectors);
            lengths[{std::min(a,b),std::max(a,b)}]+=std::hypot(units(l.dx),units(l.dy));
        }
        for(const auto &[key,len]:lengths){shared[key.first].push_back({key.second,len});shared[key.second].push_back({key.first,len});}
    }

    // ---- field(s): one multi-source Dijkstra per source strength (in 0.05
    // steps), so max over sources of src_j * falloff(d_j) is exact.
    std::map<int,std::vector<int>> groups;
    for(int s=0;s<n;++s)if(sources[s].strength>0.01f)groups[(int)std::lround(sources[s].strength*20)].push_back(s);
    std::vector<float> dist;std::vector<int> origin;
    for(const auto &[step,starts]:groups) {
        dijkstra(graph,door,starts,dist,&origin);
        float strength=step/20.0f;
        for(int s=0;s<n;++s) {
            if(origin[s]<0)continue;
            float f=strength*falloff(dist[s]);
            if(f>info[s].field||info[s].origin<0){info[s].field=std::max(f,info[s].field);info[s].origin=origin[s];}
        }
    }
    // Progress from the start, nearness to the exit, teleport distance.
    std::vector<int> starts;
    if(playerStart>=0) {
        dijkstra(graph,door,{playerStart},dist,nullptr);
        float far=0;for(float d:dist)if(d<1e8f)far=std::max(far,d);
        for(int s=0;s<n;++s)info[s].progress=far>0&&dist[s]<1e8f?dist[s]/far:0;
    }
    starts.clear();for(int s=0;s<n;++s)if(exitSector[s])starts.push_back(s);
    if(!starts.empty()){dijkstra(graph,door,starts,dist,nullptr);for(int s=0;s<n;++s)info[s].exit=std::max(0.0f,1-dist[s]/1024);}
    starts.clear();for(int s=0;s<n;++s)if(teleportSector[s])starts.push_back(s);
    if(!starts.empty()){dijkstra(graph,door,starts,dist,nullptr);for(int s=0;s<n;++s)info[s].teleport=dist[s];}

    // ---- Composition.
    std::vector<float> c0(n);
    for(int s=0;s<n;++s) {
        Info &in=info[s];
        float g=std::min(1.0f,gore[s]/2),m=std::min(1.0f,monsters[s]/3);
        in.war=0.5f*g+0.3f*m;
        float depth=(0.15f*in.progress+0.10f*in.exit)*(ep.e1cap?0.5f:1.0f);
        float raw=ep.base+(1-ep.base)*std::max(in.local,in.field)*ep.k+(1-0.6f*ep.base)*(0.2f*in.war+depth+(in.secret?0.15f:0.0f));
        c0[s]=in.c0=std::clamp(raw,0.0f,1.0f);
    }
    std::vector<float> c=c0;
    for(int pass=0;pass<2;++pass) {
        std::vector<float> next(n);
        for(int s=0;s<n;++s) {
            float sum=0,w=0;
            for(auto [o,len]:shared[s]){sum+=c[o]*len;w+=len;}
            next[s]=w>0?0.5f*c[s]+0.5f*sum/w:c[s];
        }
        c.swap(next);
    }
    for(int s=0;s<n;++s) {
        Info &in=info[s];
        float v=std::max(0.8f*c0[s],c[s]);
        if(ep.e1cap) {
            float cap=in.teleport<320?0.7f-0.35f*in.teleport/320:0.35f;
            v=std::min(v,cap);
        }
        in.c=std::clamp(v,0.0f,1.0f);
        float meat=smoothstep(0.35f,0.9f,in.c);
        if(ep.e1cap)meat*=in.teleport<320?1-in.teleport/320:0.0f;
        in.meat=meat;
    }
    // ---- Kind, by region (the source that gave the field).
    for(int s=0;s<n;++s) {
        Info &in=info[s];
        float g=std::min(1.0f,gore[s]/2);
        float own=fleshW[s]+stoneW[s],ownFlesh=own>0?fleshW[s]/own:0,ownHell=total[s]>0?(hell[s]+trans[s])/total[s]:0;
        float srcFlesh=in.origin>=0?sources[in.origin].flesh:0;
        float p=std::clamp(ep.prior+0.6f*srcFlesh+0.25f*ownFlesh*std::min(1.0f,ownHell/0.2f)+0.3f*g,0.0f,1.0f);
        uint32_t region=in.origin>=0?(uint32_t)in.origin:0xffffu;
        float roll=(hash32(seed^region*0x9e3779b9u^0x6b43a9b5u)&0xffffff)/16777216.0f;
        bool flesh=roll<p;
        if(ownHell>=0.25f&&ownFlesh>=0.6f)flesh=true;
        if(ownHell>=0.25f&&ownFlesh<=0.15f&&hot[s]>0)flesh=false;
        in.flesh=flesh;
    }

    // ---- Log.
    float lo=1,hi=0,mean=0;int bands[5]={},fleshCount=0,sourceCount=0;
    for(int s=0;s<n;++s) {
        float v=info[s].c;lo=std::min(lo,v);hi=std::max(hi,v);mean+=v;
        ++bands[v<0.15f?0:v<0.35f?1:v<0.55f?2:v<0.8f?3:4];
        fleshCount+=info[s].flesh;sourceCount+=sources[s].strength>0.01f;
    }
    mean/=n;
    char name[9]={};
    if(lump>=0)memcpy(name,lumpinfo[lump].name,8);
    fprintf(stderr,"3D corruption: %s, %d sectors, min %.2f mean %.2f max %.2f; bands <.15 %d, <.35 %d, <.55 %d, <.8 %d, >=.8 %d; "
            "flesh %d, stone %d; %d source sectors, R %.0f\n",
            name,n,lo,mean,hi,bands[0],bands[1],bands[2],bands[3],bands[4],fleshCount,n-fleshCount,sourceCount,ep.radius);
    if(debugRequested()&&settings.autoDetailDebug) {
        for(int s=0;s<n;++s) {
            const Info &in=info[s];
            float dx=0,dy=0;
            if(in.origin>=0){dx=sources[in.origin].x-in.cx;dy=sources[in.origin].y-in.cy;float l=std::hypot(dx,dy);if(l>1){dx/=l;dy/=l;}else dx=dy=0;}
            fprintf(stderr,"  corruption sector %d: C %.2f (C0 %.2f, local %.2f, field %.2f, war %.2f, progress %.2f, exit %.2f%s%s) %s, "
                    "source %d (%.2f) dir %.2f %.2f, meat %.2f, at %.0f %.0f\n",
                    s,in.c,in.c0,in.local,in.field,in.war,in.progress,in.exit,in.secret?", secret":"",in.teleport<320?", near teleport":"",
                    in.flesh?"flesh":"stone",in.origin,in.origin>=0?sources[in.origin].strength:0.0f,dx,dy,in.meat,in.cx,in.cy);
        }
    }
}
void ensure() {
    if(builtLevel.load(std::memory_order_acquire)==r_levelserial&&(int)info.size()==numsectors)return;
    std::lock_guard<std::mutex> lock(buildMutex);
    if(builtLevel.load(std::memory_order_relaxed)==r_levelserial&&(int)info.size()==numsectors)return;
    build();
    builtLevel.store(r_levelserial,std::memory_order_release);
}
bool valid(int sector) {
    if(sector<0||sector>=numsectors)return false;
    ensure();return (size_t)sector<info.size();
}

// ---------------------------------------------------------------------------
// Debug view: floors painted by value, an arrow toward the source.
constexpr int corruptionKeyBase=-0x5E000000;
constexpr int debugBands=10;
std::unordered_map<uint32_t,byte> nearest;
byte paletteIndex(int r,int g,int b) {
    uint32_t key=(uint32_t)r<<16|(uint32_t)g<<8|(uint32_t)b;
    auto found=nearest.find(key);if(found!=nearest.end())return found->second;
    const byte *pal=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
    int best=INT_MAX;byte match=0;
    for(int i=0;i<256;++i){int dr=pal[i*3]-r,dg=pal[i*3+1]-g,db=pal[i*3+2]-b,d=3*dr*dr+4*dg*dg+2*db*db;if(d<best){best=d;match=(byte)i;}}
    return nearest[key]=match;
}
// Band 0-9 by value, kind 0 stone (stripes) or 1 flesh (dots); 20: arrow.
Image &debugImage(int band,int kind) {
    int key=corruptionKeyBase+(band==20?64:band*2+kind);
    auto found=images.find(key);if(found!=images.end())return found->second;
    const int w=band==20?32:16,h=band==20?16:16;
    std::vector<byte> px((size_t)w*h*2,0);
    if(band==20) {
        byte ink=paletteIndex(255,255,255),rim=paletteIndex(0,0,0);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
            int dy=std::abs(y*2+1-h)/2; // 0 on the axis
            bool shaft=x<20&&dy<=1,head=x>=18&&dy<=(w-1-x)/2;
            bool edge=!shaft&&!head&&((x<21&&dy<=2)||(x>=17&&dy<=(w-x)/2+1));
            if(shaft||head){px[(y*w+x)*2]=ink;px[(y*w+x)*2+1]=255;}
            else if(edge){px[(y*w+x)*2]=rim;px[(y*w+x)*2+1]=255;}
        }
    } else {
        float t=(band+0.5f)/debugBands;
        int r=t<0.5f?(int)(510*t):255,g=t<0.5f?255:(int)(510*(1-t)),b=0;
        byte ink=paletteIndex(r,g,b);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
            bool on=kind?((x%4)<2&&(y%4)<2):((x+y)%8<4);
            if(on){px[(y*w+x)*2]=ink;px[(y*w+x)*2+1]=255;}
        }
    }
    return images.emplace(key,upload(w,h,px.data())).first->second;
}
std::vector<Vertex> debugFloors; // per leaf triangles, mode carries the sector
unsigned debugLevel=~0u;
} // namespace

float sectorCorruption(int sector) {return valid(sector)?info[sector].c:0;}
int sectorHellKind(int sector) {return valid(sector)?(info[sector].flesh?1:0):0;}
float sectorFleshGrowth(int sector) {return valid(sector)?info[sector].meat:0;}
bool sectorCorruptionSource(int sector,float &x,float &y) {
    if(!valid(sector)||info[sector].origin<0)return false;
    const Source &s=sources[info[sector].origin];x=s.x;y=s.y;return true;
}
bool sectorCorruptionDir(int sector,float &dx,float &dy) {
    float x,y;
    dx=dy=0;
    if(!sectorCorruptionSource(sector,x,y))return false;
    float ex=x-info[sector].cx,ey=y-info[sector].cy,l=std::hypot(ex,ey);
    if(l<8)return false;
    dx=ex/l;dy=ey/l;return true;
}
float pointCorruption(float x,float y,int sector) {
    if(sector<0&&numsectors>0)sector=sectorAtPoint(x,y);
    if(!valid(sector))return 0;
    const Info &in=info[sector];
    if(in.origin<0)return in.c;
    const Source &s=sources[in.origin];
    auto f=[&](float d){float q=d/falloffRadius;return 1/(1+q*q);};
    float delta=f(std::hypot(s.x-x,s.y-y))-f(std::hypot(s.x-in.cx,s.y-in.cy));
    return std::clamp(in.c+0.15f*s.strength*delta,0.0f,1.0f);
}
void buildCorruptionDebug(const Uniforms &camera) {
    if(!settings.autoDetailDebug||!debugRequested()||gamestate!=GS_LEVEL||levelSerial!=r_levelserial||floors.empty()||
       sectorFloors.size()<(size_t)numsectors||numsectors<=0)return;
    ensure();
    if(debugLevel!=r_levelserial) {
        debugLevel=r_levelserial;debugFloors.clear();
        for(int s=0;s<numsectors;++s) {
            const sector_t &sec=sectors[s];
            for(int leaf:sectorFloors[s]) {
                if(leaf<0||leaf>=(int)floors.size())continue;
                const auto &poly=floors[leaf];
                for(size_t k=1;k+1<poly.size();++k)
                    for(Point p:{poly[0],poly[k],poly[k+1]}) {
                        Vertex v{};v.x=p.x;v.y=p.y;v.z=units(sec.floorheight);v.u=p.x;v.v=-p.y;v.mode=MODE_BLOOD|sectorMode(&sec);
                        debugFloors.push_back(v);
                    }
            }
        }
    }
    const float ex=camera.eye[0],ey=camera.eye[1];
    for(const Vertex &base:debugFloors) {
        int s=int(base.mode>>MODE_SECTOR_SHIFT)-1;
        if(s<0||s>=numsectors)continue;
        const Info &in=info[s];
        int band=std::min(debugBands-1,(int)(in.c*debugBands));
        int kind=in.flesh?1:0;
        debugImage(band,kind);
        Vertex v=base;
        v.z=floorZ(&sectors[s])+decalLift(v.x,v.y,camera)+0.1f;
        v.light=1;v.red=0;v.green=1;v.blue=0;v.lampTint=0xFFFFFFFFu;
        batches[corruptionKeyBase+band*2+kind].push_back(v);
    }
    // Arrows toward the source at the sector centres near the eye.
    const Image &arrow=debugImage(20,0);
    for(int s=0;s<numsectors;++s) {
        const Info &in=info[s];
        float dx,dy;
        if(std::hypot(in.cx-ex,in.cy-ey)>1536||!sectorCorruptionDir(s,dx,dy))continue;
        int at=sectorAtPoint(in.cx,in.cy);
        if(at!=s)continue; // the centre lies outside the sector (a ring, an L)
        float z=floorZ(&sectors[s])+0.6f+decalLift(in.cx,in.cy,camera);
        float px=-dy,py=dx,hl=float(arrow.width),hw=float(arrow.height)*0.5f;
        auto vtx=[&](float along,float side,float u,float t) {
            Vertex v{};v.x=in.cx+dx*along+px*side;v.y=in.cy+dy*along+py*side;v.z=z;v.u=u;v.v=t;
            v.mode=MODE_BLOOD|sectorMode(&sectors[s]);v.light=1;v.green=1;v.lampTint=0xFFFFFFFFu;return v;
        };
        Vertex a=vtx(-hl*0.5f,-hw,0,0),b=vtx(hl*0.5f,-hw,(float)arrow.width,0),c=vtx(hl*0.5f,hw,(float)arrow.width,(float)arrow.height),d=vtx(-hl*0.5f,hw,0,(float)arrow.height);
        auto &out=batches[corruptionKeyBase+64];
        for(const Vertex &v:{a,b,c,a,c,d})out.push_back(v);
    }
}
void corruptionShutdown() {
    std::lock_guard<std::mutex> lock(buildMutex);
    info.clear();sources.clear();debugFloors.clear();builtLevel=~0u;debugLevel=~0u;
}
} // namespace doom3d
