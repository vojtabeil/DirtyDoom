/* [personal] Autodetail: small, purely visual wear generated from the map
   itself, deterministic (seeded from a hash of the map's lumps, integer
   maths), drawn by world/wear.glsl over the artwork before lighting, so the
   bake, sun and dynamic lights fall on it as on the original texels.
   - Grime (6): a ragged dark band at the foot of indoor walls, and a dark
     margin on the floor along the walls (deeper into concave corners, where
     two walls are near).
   - Waterline (7): the walls of liquid sectors are stained just above the
     liquid in its colour; lava leaves a taller sooty band.
   - Soot (8): walls and ceilings blackened above burning decorations.
   - Blood (9): a dried stain with a few drops under corpses placed in the map.
   - Puddles (5, wear's own kind): a few dark damp patches on indoor floors.
   - Wall marks (10-16, autodetail_marks.cpp): scrapes, claws, scuffs,
     bullet pocks, cracks, rust runs, blood smears (autoDetailMarks).
   Settings: autoDetail (on/off), autoDetailAmount (strength). Records are
   rebuilt when the level or those settings change. */
#include "internal.h"

namespace doom3d {
namespace {
enum { AD_PUDDLE=5,AD_GRIME=6,AD_WATERLINE=7,AD_SOOT=8,AD_BLOOD=9 };
std::vector<AutoDetailRecord> records;
std::vector<float> dirtCodes; // [personal] dirt field context per sector
unsigned builtLevel=~0u;
int builtKey=-1;
bool builtWithCells=false;

uint32_t fnv(uint32_t h,const unsigned char *p,size_t n) {for(size_t i=0;i<n;++i){h^=p[i];h*=16777619u;}return h;}

// The map's identity: FNV-1a over its lumps, so PWAD maps in the same slot
// differ, and loading a save gives the same result as a fresh start.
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
float unit(uint32_t seed,uint32_t a,uint32_t b=0) {return (hash32(seed^a*2654435761u^b*0x9e3779b9u)&0xffffff)/16777216.0f;}

bool flatNamed(int flat,const char *prefix) {
    if(flat<0||flat>=numflats)return false;
    char name[9]={};memcpy(name,lumpinfo[firstflat+flat].name,8);
    return strncmp(name,prefix,strlen(prefix))==0;
}
bool movingSector(int i) {return sectors[i].tag!=0||sectors[i].specialdata!=nullptr;}

// Decorations from the map's THINGS lump (not live mobjs: saves and
// monsters moving things must not change the result).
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
int sectorAt(int x,int y) {return int(R_PointInSubsector((fixed_t)x*FRACUNIT,(fixed_t)y*FRACUNIT)->sector-sectors);}

// Fire decorations: (soot radius, height of the flame above the floor).
bool fireThing(int type,float &radius,float &top) {
    switch(type) {
    case 35: radius=40;top=56;return true;            // candelabra
    case 44:case 45:case 46: radius=52;top=64;return true; // tall torches
    case 55:case 56:case 57: radius=36;top=40;return true; // short torches
    case 70: radius=48;top=40;return true;            // burning barrel (Doom II)
    default: return false;
    }
}
// Corpses and gore: blood stain radius.
float bloodThing(int type) {
    switch(type) {
    case 10:case 12: return 22;                       // bloody mess
    case 15:case 18:case 19:case 20: return 14;       // dead player, zombieman, sergeant, imp
    case 21: return 18;                               // dead demon
    case 22: return 16;                               // dead cacodemon
    case 24: return 26;                               // pool of blood and guts
    case 79:case 80:case 81: return 18;               // pools of blood (Doom II)
    case 49:case 50:case 51:case 52:case 53:case 63: return 8; // hanging bodies drip
    default: return 0;
    }
}

int settingsKey() {return settings.autoDetail?1+(int)std::lround(settings.autoDetailAmount*100)+(settings.autoDetailMarks?1000+1000*(int)std::lround(settings.autoDetailMarksAmount*100):0)+300000*(int)std::lround(settings.dirtAmount*20):0;}

void build(bool cellsReady) {
    records.clear();dirtCodes.clear();
    if(!settings.autoDetail||numsectors<=0)return;
    float amount=std::clamp(settings.autoDetailAmount,0.0f,1.5f);
    int lump=mapLump();
    uint32_t seed=mapHash(lump);
    // Grime: indoor, solid-floored sectors; a little less outdoors.
    for(int i=0;i<numsectors;++i) {
        const sector_t &s=sectors[i];
        bool liquid=(size_t)i<sectorMist.size()&&sectorMist[i].liquid;
        if(liquid||s.floorpic==skyflatnum)continue;
        bool outdoor=s.ceilingpic==skyflatnum;
        float g=amount*(outdoor?0.25f:0.5f)*(0.7f+0.6f*unit(seed,(uint32_t)i,1));
        if(g<0.02f)continue;
        float wallBand=10+10*unit(seed,(uint32_t)i,2),floorReach=8+8*unit(seed,(uint32_t)i,3);
        records.push_back({i,{(float)AD_GRIME,g,wallBand,floorReach},{(float)(hash32(seed^(uint32_t)i*0x85ebca6bu)&0xffff),0,0,0}});
    }
    // Waterlines on the walls of liquid sectors.
    for(int i=0;i<numsectors;++i) {
        if((size_t)i>=sectorMist.size()||!sectorMist[i].liquid)continue;
        int flat=flattranslation[sectors[i].floorpic];
        std::array<float,3> tint={0.62f,0.66f,0.72f};float band=6,strength=0.6f;
        if(sectorMist[i].hot) {tint={0.36f,0.31f,0.28f};band=24;strength=0.75f;}
        else if(flatNamed(flat,"NUKAGE"))tint={0.55f,0.78f,0.36f};
        else if(flatNamed(flat,"BLOOD"))tint={0.62f,0.2f,0.16f};
        else if(flatNamed(flat,"SLIME"))tint={0.62f,0.52f,0.36f};
        band*=0.8f+0.4f*unit(seed,(uint32_t)i,4);
        records.push_back({i,{(float)AD_WATERLINE,band,strength*std::min(amount*1.4f,1.0f),0},
                           {tint[0],tint[1],tint[2],(float)(hash32(seed^(uint32_t)i*0xc2b2ae35u)&0xffff)}});
    }
    // Soot above fires and blood under corpses, from the map's own things.
    int bloods=0;
    for(const MapThing &t:mapThings(lump)) {
        if(t.flags&16)continue; // multiplayer only
        float radius=0,top=0;
        bool fire=fireThing(t.type,radius,top);
        float blood=fire?0:bloodThing(t.type);
        if(!fire&&blood<=0)continue;
        int sector=sectorAt(t.x,t.y);
        if(sector<0||sector>=numsectors)continue;
        uint32_t own=hash32(seed^(uint32_t)(t.x*73856093)^(uint32_t)(t.y*19349663)^(uint32_t)t.type);
        if(fire) {
            if(sectors[sector].ceilingpic==skyflatnum&&radius<48)continue;
            float floor=units(sectors[sector].floorheight);
            records.push_back({sector,{(float)AD_SOOT,(float)t.x,(float)t.y,floor+top},{radius*(0.85f+0.3f*unit(own,1)),std::min(amount*1.1f,1.0f),(float)(own&0xffff),0}});
        } else if(bloods<96) {
            ++bloods;
            records.push_back({sector,{(float)AD_BLOOD,(float)t.x+0.5f,(float)t.y+0.5f,blood*(0.85f+0.3f*unit(own,2))},{(float)(own&0xffff),std::min(amount*1.2f,1.0f),0,0}});
        }
    }
    // A few puddles: indoor, still, dry, plain rooms, far from the walls.
    builtWithCells=cellsReady;
    if(cellsReady) {
        std::vector<int> best(numsectors,-1);std::vector<float> score(numsectors,-1);
        for(size_t c=0;c<seamCells.size();++c) {
            int own=seamCells[c].own;
            if(own==noSector||own<0||own>=numsectors)continue;
            const sector_t &s=sectors[own];
            if(movingSector(own)||s.ceilingpic==skyflatnum||((size_t)own<sectorMist.size()&&sectorMist[own].liquid))continue;
            float room=contactCells[4*c]/255.0f*48;
            if(room<28)continue;
            float sc=room+10*unit(seed,(uint32_t)c,5);
            if(sc>score[own]){score[own]=sc;best[own]=(int)c;}
        }
        std::vector<int> order;
        for(int i=0;i<numsectors;++i)if(best[i]>=0)order.push_back(i);
        std::sort(order.begin(),order.end(),[&](int a,int b){return hash32((uint32_t)a^seed^0x1234567u)<hash32((uint32_t)b^seed^0x1234567u);});
        std::vector<std::array<float,2>> placed;
        int wanted=(int)std::lround(3*std::min(amount/0.6f,1.5f));
        for(int sector:order) {
            if((int)placed.size()>=wanted)break;
            int cell=best[sector];
            float x=std::floor(mapOrigin[0]+(cell%mapWidth+0.5f)*mapCell)+0.5f,y=std::floor(mapOrigin[1]+(cell/mapWidth+0.5f)*mapCell)+0.5f;
            bool apart=true;for(auto &p:placed)apart=apart&&std::hypot(p[0]-x,p[1]-y)>=512;
            if(!apart)continue;
            placed.push_back({x,y});
            uint32_t own=hash32(seed^(uint32_t)sector*0x27d4eb2fu);
            records.push_back({sector,{(float)AD_PUDDLE,x,y,8+8*unit(own,6)},{(float)(own&0xffff),0,0,0.55f*std::min(amount/0.6f,1.0f)}});
        }
    }
    if(settings.autoDetailMarks)autoDetailWallMarks(seed,lump,amount,settings.autoDetailMarksAmount,records);
    autoDetailDirt(seed,lump,std::clamp(settings.dirtAmount,0.0f,2.0f)*std::min(amount/0.6f,1.5f),dirtCodes,records);
    fprintf(stderr,"3D autodetail: map hash %08x, %zu records.\n",seed,records.size());
}
} // namespace

const std::vector<AutoDetailRecord> &autoDetailRecords() {
    static const std::vector<AutoDetailRecord> none;
    if(!settings.autoDetail||gamestate!=GS_LEVEL||levelSerial!=r_levelserial)return none;
    bool cells=contactCells.size()>=(size_t)mapWidth*mapHeight*4&&seamCells.size()>=(size_t)mapWidth*mapHeight&&mapWidth>0;
    if(builtLevel!=r_levelserial||builtKey!=settingsKey()||(cells&&!builtWithCells)) {
        builtLevel=r_levelserial;builtKey=settingsKey();build(cells);
    }
    return records;
}
float autoDetailDirtCode(int sector) {
    if(!settings.autoDetail||sector<0||(size_t)sector>=dirtCodes.size())return 0;
    return dirtCodes[sector];
}
void autoDetailShutdown() {dirtCodes.clear();records.clear();builtLevel=~0u;builtKey=-1;builtWithCells=false;}
} // namespace doom3d
