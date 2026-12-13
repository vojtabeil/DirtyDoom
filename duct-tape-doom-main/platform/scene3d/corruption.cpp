/* [personal] Corruption gradient: how far hell has eaten into each sector
   (0 clean UAC base .. 1 pure hell), and what kind of hell it is (stone and
   fire, or flesh). Every generator (dirt, marks, cards, props, infrastructure,
   flesh growth, bile pools) reads it through sectorCorruption() and
   sectorHellKind(), so the "infection" reads consistently across a level.

   This first version is a simple estimate (episode base + hellish texture
   share of the sector and its neighbours + nearness to lava, blood and gore
   floors); the formula lives only in build() so it can be refined without
   touching the generators. Deterministic: map data only. */
#include "internal.h"

namespace doom3d {
namespace {
std::vector<float> corruption;
std::vector<unsigned char> fleshKind;
unsigned builtLevel=~0u;

bool prefixed(const char *name,std::initializer_list<const char*> prefixes) {
    for(const char *p:prefixes)if(strncmp(name,p,strlen(p))==0)return true;
    return false;
}
// Wall textures: 2 flesh/skin/gore, 1 hell stone/fire/marble faces, 0 other.
int wallHell(int texture) {
    if(texture<=0)return 0;
    char name[9]={};R_TextureName(texture,name);
    if(prefixed(name,{"SKIN","SP_FACE","SP_HOT","GSTGARG","SKSNAKE","SKSPINE","SKULWAL","SLOPPY","BFALL","SFALL","FIREBLU"}))return 2;
    if(prefixed(name,{"MARB","SP_ROCK","ROCKRED","FIRE","GSTONE","GSTVINE","GSTSATYR","GSTLION","WOODGARG","WOODSKUL","CRACKLE","FIREWALL","FIRELAV","FIREMAG"}))return 1;
    return 0;
}
// Floors: 2 blood/flesh, 1 lava/hell rock, 0 other.
int flatHell(int pic) {
    if(pic<0||pic>=numflats)return 0;
    char name[9]={};memcpy(name,lumpinfo[firstflat+flattranslation[pic]].name,8);
    if(prefixed(name,{"BLOOD","FLAT5_7","FLAT5_8","SFLR"}))return 2;
    if(prefixed(name,{"LAVA","RROCK","FLAT5_6","MFLR8_2","FLOOR6_1","FLOOR6_2"}))return 1;
    return 0;
}
float episodeBase() {
    if(gamemode==commercial)return gamemap<=11?0.05f:gamemap<=20?0.35f:0.45f;
    switch(gameepisode){case 1:return 0.0f;case 2:return 0.15f;case 3:return 0.45f;default:return 0.5f;}
}

void build() {
    int n=numsectors;
    corruption.assign(n,0);fleshKind.assign(n,0);
    if(n<=0)return;
    std::vector<float> hell(n,0),flesh(n,0),length(n,0);
    for(int i=0;i<numlines;++i) {
        const line_t &l=lines[i];
        float len=std::hypot(units(l.v2->x-l.v1->x),units(l.v2->y-l.v1->y));
        for(int side=0;side<2;++side) {
            if(l.sidenum[side]<0)continue;
            const side_t &sd=sides[l.sidenum[side]];
            int s=int(sd.sector-sectors);
            int k=std::max({wallHell(sd.midtexture),wallHell(sd.toptexture),wallHell(sd.bottomtexture)});
            length[s]+=len;
            if(k>=1)hell[s]+=len;
            if(k==2)flesh[s]+=len;
        }
    }
    std::vector<float> own(n,0),ownFlesh(n,0);
    for(int s=0;s<n;++s) {
        float share=length[s]>0?hell[s]/length[s]:0;
        int fk=std::max(flatHell(sectors[s].floorpic),flatHell(sectors[s].ceilingpic));
        own[s]=std::clamp(share+(fk?0.35f:0.0f),0.0f,1.0f);
        ownFlesh[s]=(length[s]>0?flesh[s]/length[s]:0)+(fk==2?0.5f:0.0f);
    }
    // Spread to neighbours (two passes over shared two-sided lines).
    std::vector<float> spread=own;
    for(int pass=0;pass<2;++pass) {
        std::vector<float> next=spread;
        for(int i=0;i<numlines;++i) {
            const line_t &l=lines[i];
            if(!l.frontsector||!l.backsector)continue;
            int a=int(l.frontsector-sectors),b=int(l.backsector-sectors);
            next[a]=std::max(next[a],spread[b]*0.6f);next[b]=std::max(next[b],spread[a]*0.6f);
        }
        spread.swap(next);
    }
    float base=episodeBase();
    bool e1=gamemode!=commercial&&gameepisode==1;
    for(int s=0;s<n;++s) {
        float c=base+0.85f*spread[s];
        if(e1)c=std::min(c,0.45f); // E1: hell only touches the base around teleports and the end
        corruption[s]=std::clamp(c,0.0f,1.0f);
        fleshKind[s]=ownFlesh[s]>0.15f||(gameepisode>=3&&((uint32_t)s*2654435761u>>28)<5)?1:0;
    }
}
void ensure() {
    if(builtLevel==r_levelserial&&(int)corruption.size()==numsectors)return;
    builtLevel=r_levelserial;build();
}
} // namespace

float sectorCorruption(int sector) {
    if(sector<0||sector>=numsectors)return 0;
    ensure();return corruption[sector];
}
int sectorHellKind(int sector) {
    if(sector<0||sector>=numsectors)return 0;
    ensure();return fleshKind[sector];
}
void corruptionShutdown() {corruption.clear();fleshKind.clear();builtLevel=~0u;}
} // namespace doom3d
