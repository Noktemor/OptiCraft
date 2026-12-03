#include "world/structures/Temple_Layout.h"
#include "world/structures/Dungeon_Regions.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace {
constexpr int W=49,H=19;
constexpr uint16_t untouched=0xffffu;
constexpr Block_Types stone=Block_Types::Stone;

uint32_t pattern(uint32_t seed,int x,int y,int z){
    uint64_t h=Dungeon_Regions::mix(uint64_t(seed)^0x4255524945445445ull);
    h=Dungeon_Regions::mix(h^uint32_t(x));h=Dungeon_Regions::mix(h^uint32_t(y));
    return uint32_t(Dungeon_Regions::mix(h^uint32_t(z)));
}

struct Builder {
    std::vector<uint16_t> grid=std::vector<uint16_t>(W*H*W,untouched);
    Temple_Layout out;
    uint32_t seed;
    bool ruin;
    explicit Builder(uint32_t s,bool r):seed(s),ruin(r){out.ruin=r;}
    static constexpr size_t index(int x,int y,int z){return (size_t(y)*W+size_t(z))*W+size_t(x);}
    void set(int x,int y,int z,Block_Types t){
        if(x>=0&&x<W&&y>=0&&y<H&&z>=0&&z<W)grid[index(x,y,z)]=uint16_t(t);
    }
    void fill(int x0,int y0,int z0,int x1,int y1,int z1,Block_Types t){
        for(int y=y0;y<=y1;++y)for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x)set(x,y,z,t);
    }
    Block_Types brick(int x,int y,int z) const {
        const uint32_t h=pattern(seed,x,y,z);
        if(ruin)return h%7==0?Block_Types::Deep_Stone:(h%3==0?Block_Types::Mossy_Stone:stone);
        return h%19==0?Block_Types::Mossy_Stone:(h%7==0?Block_Types::Sun_Stone:stone);
    }
    void floor(int x0,int z0,int x1,int z1,int y){
        for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){
            set(x,y, z,brick(x,y,z));
            // Two layers of foundations remove the thin-air seam under a
            // slightly uneven surface without filling huge underground cubes.
            set(x,y-1,z,brick(x,y-1,z));
            set(x,y-2,z,stone);
        }
    }
    void ruin_column(int x,int z,int top){
        for(int y=6;y<=top;++y){
            const bool cracked=ruin&&(y>7)&&(pattern(seed,x,y,z)%5==0);
            if(!cracked)set(x,y,z,brick(x,y,z));
        }
        set(x,top+1,z,Block_Types::Stone_Slab);
    }
    void public_chest(int x,int z){
        const Temple_Block c{x,6,z,Block_Types::Chest};out.chests.push_back(c);set(x,6,z,c.type);
    }
    void secret_chest(int x,int z){
        const Temple_Block c{x,6,z,Block_Types::Chest};out.chests.push_back(c);
        out.secret_chests.push_back(c);set(x,6,z,c.type);
    }
    void pit(int x,int z){
        // Fall into a contained, finite pool of lava. Solid corners and an
        // alternative 2-wide walkway keep the mandatory path passable.
        for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx){
            const int xx=x+dx,zz=z+dz;
            set(xx,0,zz,stone);
            set(xx,1,zz,Block_Types::Lava);
            for(int y=2;y<=8;++y)set(xx,y,zz,Block_Types::Air);
            out.hazards.push_back({xx,1,zz,Block_Types::Lava});
        }
        // Contain lava without requiring a full underground floor slab.
        for(int delta=-2;delta<=2;++delta){
            for(int y=0;y<=4;++y){
                set(x+delta,y,z-2,stone);set(x+delta,y,z+2,stone);
                set(x-2,y,z+delta,stone);set(x+2,y,z+delta,stone);
            }
        }
    }
    void hidden_niche(int x,int z){
        // Sealed 5x5 shrine. One outer wall is deliberately only one block
        // thick: treasure is discoverable by mining, not an unreachable spawn.
        fill(x-2,6,z-2,x+2,9,z+2,stone);
        fill(x-1,6,z-1,x+1,8,z+1,Block_Types::Air);
        set(x,9,z,Block_Types::Sun_Stone);
        secret_chest(x,z);
    }
    void sanctuary(){
        // A processional terrace and a roofed 27x24 ceremonial hall.
        floor(18,37,30,44,5);
        floor(10,11,38,38,5);
        fill(10,6,11,38,14,38,Block_Types::Air);
        // Outer ring with three-block doorway on the south face.
        for(int y=6;y<=12;++y){
            for(int z=12;z<=37;++z){set(11,y,z,brick(11,y,z));set(37,y,z,brick(37,y,z));}
            for(int x=11;x<=37;++x){set(x,y,12,brick(x,y,12));set(x,y,37,brick(x,y,37));}
        }
        fill(22,6,37,26,9,37,Block_Types::Air);
        // One-step stairs/porch and upright archway pillars.
        floor(21,37,27,41,5);
        for(int x:{18,30})for(int z:{39,42})ruin_column(x,z,10);
        for(int x:{14,34})for(int z:{17,30})ruin_column(x,z,11);
        // Broken crossbeams and skylight; hall remains bright enough to explore.
        for(int z=12;z<=37;++z)for(int x=11;x<=37;++x){
            if((x>=21&&x<=27&&z>=20&&z<=26) ||
               (pattern(seed,x,13,z)%23==0))continue;
            set(x,13,z,brick(x,13,z));
        }
        for(int x=19;x<=29;++x)for(int z=19;z<=28;++z)
            if(x==19||x==29||z==19||z==28)set(x,14,z,brick(x,14,z));
        // Side altars, public relic chest and an enclosed breakable treasure niche.
        set(24,6,15,Block_Types::Sun_Stone);
        set(23,7,15,Block_Types::Torch);set(25,7,15,Block_Types::Torch);
        public_chest(24,17);public_chest(33,30);
        hidden_niche(16,17);
        // Central 3x3 fall trap; east/west bypass is intentionally open.
        pit(24,26);
        // Accent fissures outside the mandatory route.
        for(int x:{13,35})for(int z:{21,33})
            if(pattern(seed,x,7,z)%3==0)set(x,6,z,Block_Types::Moss);
    }
    void broken_ruins(){
        // Three scattered foundations with an exposed central altar.
        floor(8,9,40,40,5);
        fill(8,6,9,40,12,40,Block_Types::Air);
        // Broken peripheral walls with deterministic openings and isolated towers.
        for(int x=10;x<=38;++x)for(int y=6;y<=9;++y){
            if(pattern(seed,x,y,12)%5!=0)set(x,y,12,brick(x,y,12));
            if(pattern(seed,x,y,37)%3!=0)set(x,y,37,brick(x,y,37));
        }
        for(int z=12;z<=37;++z)for(int y=6;y<=9;++y){
            if(pattern(seed,11,y,z)%4!=0)set(11,y,z,brick(11,y,z));
            if(pattern(seed,37,y,z)%4!=0)set(37,y,z,brick(37,y,z));
        }
        // Ensure a known public entrance regardless of generated wall fragments.
        fill(22,6,37,26,9,37,Block_Types::Air);
        for(const auto [x,z]:{std::pair{13,15},std::pair{35,15},std::pair{13,34},std::pair{35,34},
                             std::pair{20,20},std::pair{29,27}}){
            ruin_column(x,z,7+int(pattern(seed,x,0,z)%5u));
        }
        for(int z=17;z<=33;++z)for(int x=16;x<=32;++x){
            if(pattern(seed,x,12,z)%13==0){
                set(x,6,z,brick(x,6,z));
                if(pattern(seed,x,8,z)%4==0)set(x,7,z,brick(x,7,z));
            }
        }
        // Accessible central relic and a secondary cache in the side yard.
        set(24,6,18,Block_Types::Sun_Stone);
        set(24,7,18,Block_Types::Torch);
        public_chest(24,16);public_chest(34,29);
        hidden_niche(16,16);
        pit(23,25);
        // Rubble piles are deterministic, discontinuous and stay away from entrance.
        for(int z=13;z<=36;++z)for(int x=12;x<=36;++x){
            const auto r=pattern(seed,x,15,z)%127u;
            if(r<4 && (x<20||x>29) && (z<21||z>29))set(x,6,z,brick(x,6,z));
        }
    }
    Temple_Layout finish(){
        // Last-write-wins markers: later facade/rubble must never overwrite loot.
        for(const auto& c:out.chests)set(c.x,c.y,c.z,c.type);
        for(const auto& h:out.hazards)set(h.x,h.y,h.z,h.type);
        constexpr int T=Temple_Layout::tile_size,C=Temple_Layout::tile_count;
        out.blocks.reserve(18000);
        for(int tz=0;tz<C;++tz)for(int tx=0;tx<C;++tx){
            out.tile_offsets[size_t(tz*C+tx)]=uint32_t(out.blocks.size());
            for(int y=0;y<H;++y)
              for(int z=tz*T;z<std::min(W,(tz+1)*T);++z)
                for(int x=tx*T;x<std::min(W,(tx+1)*T);++x){
                    const auto type=grid[index(x,y,z)];
                    if(type!=untouched)out.blocks.push_back({x,y,z,Block_Types(type)});
                }
        }
        out.tile_offsets.back()=uint32_t(out.blocks.size());
        return std::move(out);
    }
};
}

Temple_Layout make_temple_layout(uint32_t seed,bool ruin){
    Builder b(seed,ruin);
    if(ruin)b.broken_ruins();else b.sanctuary();
    return b.finish();
}
