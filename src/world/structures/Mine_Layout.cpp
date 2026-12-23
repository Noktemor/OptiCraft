#include "world/structures/Mine_Layout.h"
#include "physics/Web_Contact.h"
#include "world/structures/Dungeon_Regions.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <vector>
#include <utility>

namespace {
constexpr int W=129,H=16;
constexpr uint16_t untouched=0xffffu;
constexpr Block_Types wood=Block_Types::Spruce_Planks;
constexpr Block_Types beam=Block_Types::Spruce_Log;
constexpr Block_Types rail=Block_Types::Mine_Rail;
constexpr Block_Types lantern=Block_Types::Mine_Lantern;

uint32_t random(uint32_t& state){
    state^=state<<13u; state^=state>>17u; state^=state<<5u;
    return state;
}
int roll(uint32_t& state,int count){return int(random(state)%uint32_t(count));}

struct Builder {
    std::vector<uint16_t> voxels=std::vector<uint16_t>(W*H*W,untouched);
    Mine_Layout result;
    std::vector<Mine_Block> lights; // tiny list of authored lantern candidates, including overwritten ones
    uint32_t seed;
    explicit Builder(uint32_t s):seed(s){}
    static constexpr size_t index(int x,int y,int z){return (size_t(y)*W+size_t(z))*W+size_t(x);}
    void set(int x,int y,int z,Block_Types type){
        if(x>=0 && x<W && z>=0 && z<W && y>=0 && y<H){
            voxels[index(x,y,z)]=uint16_t(type);
            if(type==lantern)lights.push_back({x,y,z,type});
        }
    }
    void slice_x(int x,int z,int floor_y){
        for(int dz=-2;dz<=2;++dz){
            set(x,floor_y,z+dz,wood);
            for(int dy=1;dy<=4;++dy)set(x,floor_y+dy,z+dz,Block_Types::Air);
        }
        // Support frame, but leave three blocks of headroom over the track.
        if(x%9==0){
            for(int side:{-2,2})for(int dy=1;dy<=4;++dy)set(x,floor_y+dy,z+side,beam);
            for(int dz=-2;dz<=2;++dz)set(x,floor_y+4,z+dz,beam);
            if((x/9)%3==0)set(x,floor_y+3,z,lantern);
        }
        if(x%9!=0)set(x,floor_y+1,z,rail);
    }
    void slice_z(int x,int z,int floor_y){
        for(int dx=-2;dx<=2;++dx){
            set(x+dx,floor_y,z,wood);
            for(int dy=1;dy<=4;++dy)set(x+dx,floor_y+dy,z,Block_Types::Air);
        }
        if(z%9==0){
            for(int side:{-2,2})for(int dy=1;dy<=4;++dy)set(x+side,floor_y+dy,z,beam);
            for(int dx=-2;dx<=2;++dx)set(x+dx,floor_y+4,z,beam);
            if((z/9)%3==0)set(x,floor_y+3,z,lantern);
        }
        if(z%9!=0)set(x,floor_y+1,z,rail);
    }
    void tunnel_x(int x0,int x1,int z,int y){
        for(int x=std::min(x0,x1);x<=std::max(x0,x1);++x)slice_x(x,z,y);
    }
    void tunnel_z(int x,int z0,int z1,int y){
        for(int z=std::min(z0,z1);z<=std::max(z0,z1);++z)slice_z(x,z,y);
    }
    void chamber(int x,int z,int y,bool treasure){
        // Compact widened alcove, connected to the corridor through the centre.
        for(int dz=-4;dz<=4;++dz)for(int dx=-4;dx<=4;++dx){
            set(x+dx,y,z+dz,(std::abs(dx)==4||std::abs(dz)==4)?Block_Types::Stone:wood);
            for(int dy=1;dy<=4;++dy)set(x+dx,y+dy,z+dz,Block_Types::Air);
        }
        for(int dx:{-3,3})for(int dz:{-3,3})
            for(int dy=1;dy<=4;++dy)set(x+dx,y+dy,z+dz,beam);
        set(x,y+3,z,lantern);
        if(treasure){
            const Mine_Block chest{x+2,y+1,z+2,Block_Types::Chest};
            result.chests.push_back(chest);set(chest.x,chest.y,chest.z,chest.type);
        }
    }
    void ramp(){
        // Actual continuous staircase between levels, one-block rise per two
        // steps. There are no ladders or disconnected vertical teleport gaps.
        for(int x=54;x<=72;++x){
            const int y=1+(x-54)/2;
            for(int dz=-2;dz<=2;++dz){
                set(x,y,64+dz,wood);
                for(int dy=1;dy<=4;++dy)set(x,y+dy,64+dz,Block_Types::Air);
            }
            if((x-54)%4==0){
                for(int side:{-2,2})for(int dy=1;dy<=3;++dy)set(x,y+dy,64+side,beam);
            }
        }
    }
    uint16_t final_id(int x,int y,int z) const {
        auto id=voxels[index(x,y,z)];
        if(id==uint16_t(Block_Types::Air)&&(y==result.lower_y+1||y==result.upper_y+1)&&
           x>0&&x<W-1&&z>0&&z<W-1&&voxels[index(x,y-1,z)]==uint16_t(wood)&&
           (voxels[index(x-1,y,z)]==uint16_t(beam)||voxels[index(x+1,y,z)]==uint16_t(beam)||
            voxels[index(x,y,z-1)]==uint16_t(beam)||voxels[index(x,y,z+1)]==uint16_t(beam))){
            const auto h=Dungeon_Regions::mix(uint64_t(seed)^0x636f6277656273ull^uint64_t(index(x,y,z)));
            if((h&15u)==0u)id=uint16_t(Web_Contact::block);
        }
        return id;
    }
    bool brood_has_approach(int x,int y,int z) const {
        if(x<=0||x>=W-1||z<=0||z>=W-1||y<=0||y>=H-1)return false;
        for(const auto& [dx,dz]:std::array<std::pair<int,int>,4>{{{1,0},{-1,0},{0,1},{0,-1}}}){
            const int a=x+dx,b=z+dz;
            const auto base=voxels[index(a,y-1,b)];
            if((base==uint16_t(wood)||base==uint16_t(Block_Types::Stone))&&
               final_id(a,y,b)==uint16_t(Block_Types::Air)&&
               voxels[index(a,y+1,b)]==uint16_t(Block_Types::Air))return true;
        }
        return false;
    }
    bool outside_lantern_glow(int x,int y,int z) const {
        // Conservative even for level-15 emitters: reserve an extra step for
        // an adjacent approach. Real propagated light is still checked at spawn.
        return std::none_of(lights.begin(),lights.end(),[&](const Mine_Block& light){
            return std::abs(x-light.x)+std::abs(y-light.y)+std::abs(z-light.z)<10 &&
                   voxels[index(light.x,light.y,light.z)]==uint16_t(lantern);
        });
    }
    Mine_Layout finalize(){
        // Late horizontal galleries may cross earlier alcoves. The final
        // treasure marker must always survive the complete topology pass.
        for(const auto& chest:result.chests)set(chest.x,chest.y,chest.z,chest.type);
        result.blocks.reserve(33000);
        constexpr int T=Mine_Layout::tile_size;
        constexpr int C=Mine_Layout::tile_count;
        uint64_t brood_priority=0;
        for(int tz=0;tz<C;++tz)for(int tx=0;tx<C;++tx){
            result.tile_offsets[std::size_t(tz*C+tx)]=uint32_t(result.blocks.size());
            for(int y=0;y<H;++y)
                for(int z=tz*T;z<std::min(W,(tz+1)*T);++z)
                    for(int x=tx*T;x<std::min(W,(tx+1)*T);++x){
                        const auto id=final_id(x,y,z);
                        if(id==uint16_t(Web_Contact::block)&&brood_has_approach(x,y,z)){
                            // Independent site-only ranking; layout RNG and old emission stay intact.
                            // Prefer a naturally dark gallery (lower first); if all are lit,
                            // its normal lantern can still be taken down by the player.
                            const uint64_t lit=uint64_t(!outside_lantern_glow(x,y,z))<<63u;
                            const uint64_t upper=uint64_t(y!=result.lower_y+1)<<62u;
                            const uint64_t priority=lit|upper|(Dungeon_Regions::mix(uint64_t(seed)^
                                0x42524f4f44574542ull^uint64_t(index(x,y,z)))>>2u);
                            if(!result.brood_web||priority<brood_priority){
                                result.brood_web=Mine_Block{x,y,z,Web_Contact::block};
                                brood_priority=priority;
                            }
                        }
                        if(id!=untouched)result.blocks.push_back({x,y,z,static_cast<Block_Types>(id)});
                    }
        }
        result.tile_offsets.back()=uint32_t(result.blocks.size());
        return std::move(result);
    }
};
}

Mine_Layout make_mine_layout(uint32_t seed){
    uint32_t rng=seed?seed:0x78f31aa5u;
    Builder b(seed);
    b.tunnel_x(12,116,64,1);
    // Each arm joins the main gallery. Short galleries create reproducible
    // branch patterns; no callbacks to neighbour chunks are required.
    for(int x:{24,44,84,104}){
        const int north=21+roll(rng,17);
        const int south=91+roll(rng,17);
        b.tunnel_z(x,north,64,1);
        b.chamber(x,north,1,roll(rng,3)!=0);
        b.tunnel_z(x,64,south,1);
        b.chamber(x,south,1,roll(rng,3)==0);
    }
    // Higher interconnected mining galleries and two ore sorting rooms.
    b.tunnel_z(64,14,115,10);
    for(int z:{32,64,96}){
        const int west=22+roll(rng,14);
        const int east=94+roll(rng,14);
        b.tunnel_x(west,108,z,10);
        b.chamber(west,z,10,z!=64);
        b.chamber(east,z,10,z==64);
    }
    b.ramp();
    // A low bypass preserves the original main track while the staircase
    // rises through its centre. The upper detour joins the second-level spine
    // without putting a solid high floor immediately over the rising steps.
    b.tunnel_z(48,64,71,1);
    b.tunnel_x(48,82,71,1);
    b.tunnel_z(82,64,71,1);
    b.tunnel_x(72,108,64,10);
    b.tunnel_z(76,64,76,10);
    b.tunnel_x(64,76,76,10);
    return b.finalize();
}
