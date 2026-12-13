// [personal] Stone debris, shared by detail_props_stone.inc (voxel stones) and
// detail_cards_stone.inc (sand, gravel, grit and scree cards): how stony a
// wall or floor is (data/texture-classes.json and a look at the DOOM.WAD art)
// and the stone colours of its texture, sampled from the texels themselves.
// Included inside an anonymous namespace of each user.

// Wall kinds: 0 none, 1 natural rock (caves, outdoor rock: boulders allowed),
// 2 cut stone, 3 hot hell rock (charred), 4 light masonry (brick, marble,
// cement: only a little), 5 loose gravel and ash.
struct StoneSurface { float weight=0; int kind=0; };
StoneSurface stoneWallOf(const char *name) {
    auto starts=[&](const char *p){return strncmp(name,p,strlen(p))==0;};
    auto is=[&](const char *n){return strcmp(name,n)==0;};
    if(!name[0]||name[0]=='-')return {};
    // Switches, doors, lights, signs and lifts never collect debris.
    for(const char *p:{"SW1","SW2","DOOR","BIGDOOR","EXIT","LITE","PLAT","STEP","SKY"})if(starts(p))return {};
    if(strstr(name,"POIS"))return {};
    if(is("ASHWALL"))return {1.0f,5};
    if(starts("SP_ROCK")||(starts("ROCK")&&!starts("ROCKRED"))||starts("TANROCK")||starts("MOSSROCK"))return {1.0f,1};
    if(starts("ROCKRED")||is("SP_HOT1"))return {0.8f,3};
    if(is("STONE")||is("STONE2")||is("STONE3")||is("STONGARG")||starts("STONE")||starts("BSTONE"))return {0.7f,2};
    if(starts("GST"))return {0.6f,2};      // green hell stone blocks, reliefs, fountains
    if(is("GRAYVINE"))return {0.5f,2};
    if(starts("SKULWAL"))return {0.3f,2};
    if(starts("MARB")||starts("CEMENT")||starts("BRICK")||starts("STUCCO")||starts("ZIMMER"))return {0.25f,4};
    return {};
}
StoneSurface stoneWall(int texture) {
    if(texture<=0||texture>=numtextures)return {};
    char name[9]={};R_TextureName(texture,name);
    return stoneWallOf(name);
}
// Floors: weight, and whether loose sand belongs on it (dirt, gravel, sandstone).
StoneSurface stoneFloorOf(const char *name,bool &sandy) {
    auto starts=[&](const char *p){return strncmp(name,p,strlen(p))==0;};
    auto is=[&](const char *n){return strcmp(name,n)==0;};
    sandy=false;
    if(is("MFLR8_3"))return {1.0f,5};                       // pebbles
    if(is("FLAT10")){sandy=true;return {1.0f,5};}           // brown gravel
    if(is("FLOOR6_2"))return {0.9f,5};                      // dark gravel
    if(is("FLAT5_7")||is("FLAT5_8"))return {1.0f,1};        // cave rubble
    if(is("MFLR8_2")){sandy=true;return {0.9f,1};}          // brown cave rock
    if(is("MFLR8_4"))return {0.8f,1};
    if(is("FLOOR7_1")){sandy=true;return {0.7f,1};}         // dirt
    if(is("FLAT5_5")){sandy=true;return {0.6f,2};}          // sandstone
    if(starts("FLAT1_"))return {0.5f,2};                    // cobbles
    if(is("MFLR8_1"))return {0.4f,2};
    if(is("FLOOR3_3"))return {0.35f,2};
    if(is("FLOOR1_6")||is("FLOOR6_1"))return {0.4f,3};      // hell rock
    if(is("FLAT5_4")||is("FLAT1")||starts("DEM1_5")||starts("DEM1_6"))return {0.2f,4};
    if(starts("RROCK")){sandy=true;return {0.9f,1};}
    if(starts("GRASS")||starts("GRNROCK")){sandy=true;return {0.5f,1};}
    return {};
}
StoneSurface stoneFloor(int pic,bool &sandy) {
    sandy=false;
    if(pic<0||pic>=numflats||pic==skyflatnum)return {};
    char name[9]={};memcpy(name,lumpinfo[firstflat+pic].name,8);
    for(char &c:name)c=(char)toupper((unsigned char)c);
    return stoneFloorOf(name,sandy);
}

// Five stone shades of a texture, dark to light: luma quantiles over its
// opaque texels (so a pebble wall gives its pebbles' own colours, not one
// muddy average). Cached per image for the level.
using StoneShades=std::array<std::array<int,3>,5>;
std::unordered_map<const void*,StoneShades> stoneShadeCache;
StoneShades stoneShadesOf(Image &image) {
    auto found=stoneShadeCache.find(&image);
    if(found!=stoneShadeCache.end())return found->second;
    const byte *pal=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
    std::array<int,256> histogram{};int total=0;
    for(size_t i=0;i+1<image.pixels.size();i+=2)if(image.pixels[i+1]){++histogram[image.pixels[i]];++total;}
    StoneShades out;
    for(auto &c:out)c={110,104,96};
    if(total>0) {
        std::array<int,256> order;
        for(int i=0;i<256;++i)order[i]=i;
        auto luma=[&](int i){return pal[i*3]*299+pal[i*3+1]*587+pal[i*3+2]*114;};
        std::sort(order.begin(),order.end(),[&](int a,int b){return luma(a)<luma(b);});
        static const float quantiles[5]={0.08f,0.3f,0.5f,0.7f,0.92f};
        for(int q=0;q<5;++q) {
            // The mean colour of a band of texels round the quantile (+-8%).
            int lo=(int)((quantiles[q]-0.08f)*total),hi=std::max(lo+1,(int)((quantiles[q]+0.08f)*total));
            double sum[3]={};int n=0,seen=0;
            for(int i:order) {
                int count=histogram[i];if(!count)continue;
                int a=std::max(seen,lo),b=std::min(seen+count,hi);
                if(b>a){for(int c=0;c<3;++c)sum[c]+=pal[i*3+c]*(double)(b-a);n+=b-a;}
                seen+=count;if(seen>=hi)break;
            }
            if(n)out[q]={(int)(sum[0]/n),(int)(sum[1]/n),(int)(sum[2]/n)};
        }
    }
    stoneShadeCache[&image]=out;
    return out;
}
StoneShades wallStoneShades(int texture) {
    if(texture<=0||texture>=numtextures){StoneShades s;for(auto &c:s)c={110,104,96};return s;}
    return stoneShadesOf(wallImage(texturetranslation[texture]));
}
StoneShades floorStoneShades(int pic) {
    if(pic<0||pic>=numflats||pic==skyflatnum){StoneShades s;for(auto &c:s)c={110,104,96};return s;}
    return stoneShadesOf(lumpImage(firstflat+flattranslation[pic],true));
}
// How burnt the stone of an area is: hell stone areas of the corruption
// gradient (corruption.cpp) char it; flesh areas only a little.
float stoneCharred(int sector,const StoneSurface &wall) {
    float c=std::clamp((sectorCorruption(sector)-0.3f)/0.5f,0.0f,1.0f);
    if(sectorHellKind(sector)==1)c*=0.4f;
    if(wall.kind==3)c=std::max(c,0.6f);
    return c;
}
std::array<int,3> charColor(std::array<int,3> c,float charred) {
    // Burnt: darker and desaturated toward a warm grey, but still readable
    // stone (a full soot black vanishes on hell's dark floors).
    int l=(c[0]*299+c[1]*587+c[2]*114)/1000;
    std::array<int,3> soot={l*66/100+6,l*58/100+4,l*52/100+3};
    float t=charred*0.8f;
    for(int k=0;k<3;++k)c[k]=(int)(c[k]+(soot[k]-c[k])*t);
    return c;
}
