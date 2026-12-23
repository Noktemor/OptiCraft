#include "world/structures/Ocean_Layout.h"
#include "world/structures/Dungeon_Regions.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace {
constexpr int W=49,H=23;
constexpr uint16_t untouched=0xffffu;
uint32_t pattern(uint32_t seed,int x,int y,int z){
    uint64_t h=Dungeon_Regions::mix(uint64_t(seed)^0x4f4345414e504154ull);
    h=Dungeon_Regions::mix(h^uint32_t(x));h=Dungeon_Regions::mix(h^uint32_t(y));
    return uint32_t(Dungeon_Regions::mix(h^uint32_t(z)));
}
struct Builder {
    std::vector<uint16_t> grid=std::vector<uint16_t>(W*H*W,untouched);
    Ocean_Layout out;
    uint32_t seed;
    bool ruin;
    explicit Builder(uint32_t s,bool r):seed(s),ruin(r){out.ruin=r;}
    static constexpr size_t index(int x,int y,int z){return (size_t(y)*W+size_t(z))*W+size_t(x);}
    void set(int x,int y,int z,Block_Types type){
        if(x>=0&&x<W&&y>=0&&y<H&&z>=0&&z<W)grid[index(x,y,z)]=uint16_t(type);
    }
    void fill(int x0,int y0,int z0,int x1,int y1,int z1,Block_Types type){
        for(int y=y0;y<=y1;++y)for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x)set(x,y,z,type);
    }
    Block_Types masonry(int x,int y,int z)const{
        const auto h=pattern(seed,x,y,z);
        using B=Block_Types;
        if(ruin&&h%13u==0)return B::Mossy_Stone;
        if(h%11u==0)return B::Dark_Prismarine;
        return h%7u==0?B::Wet_Stone:(y%4==0?B::Prismarine_Bricks:B::Prismarine);
    }
    void foundations(){
        for(int z=5;z<=43;++z)for(int x=5;x<=43;++x){
            set(x,2,z,Block_Types::Stone);
            set(x,3,z,masonry(x,3,z));
            set(x,4,z,masonry(x,4,z));
        }
        // Explicit water clears ridges when the accepted seabed deviates a few
        // blocks from the centre. Never use Air in a flooded corridor.
        fill(6,5,6,42,9,42,Block_Types::Water);
        // Underwater buttresses to avoid a thin floating perimeter on slopes.
        for(int x:{7,14,34,41})for(int z:{7,14,34,41})
            for(int y=0;y<=3;++y)set(x,y,z,masonry(x,y,z));
    }
    void side_wing(int x0,int x1){
        // Roofed but deliberately flooded: a three-wide open entrance leads
        // to an accessible treasure chamber, even after fluid simulation.
        for(int z=18;z<=30;++z)for(int x=x0;x<=x1;++x){
            const bool edge=x==x0||x==x1||z==18||z==30;
            if(edge){
                for(int y=5;y<=11;++y){
                    if(ruin && y>=8 && pattern(seed,x,y,z)%9u==0)continue;
                    set(x,y,z,masonry(x,y,z));
                }
            }
            if(!ruin || pattern(seed,x,12,z)%5u!=0)
                set(x,12,z,masonry(x,12,z));
        }
        const int mid=(x0+x1)/2;
        fill(mid-2,5,30,mid+2,8,30,Block_Types::Water);
        fill(x0+1,5,19,x1-1,10,29,Block_Types::Water);
        for(int x:{x0,x1})for(int z:{18,30})for(int y=12;y<=15;++y)
            if(!ruin||pattern(seed,x,y,z)%4u!=0)set(x,y,z,masonry(x,y,z));
        // Air is NOT written into these rooms. They're naturally flooded.
        for(int z:{20,28})set(mid,12,z,Block_Types::Sea_Lantern);
        out.chests.push_back({mid,5,24,Block_Types::Chest});
    }
    void sealed_reliquary(){
        // Two-block solid envelope: all six faces are closed, including bottom
        // and roof. Air is safe from source-water flow until players mine it.
        fill(18,5,18,30,16,30,Block_Types::Deep_Stone);
        for(int y=6;y<=14;++y)for(int z=20;z<=28;++z)for(int x=20;x<=28;++x){
            set(x,y,z,Block_Types::Air);
            if(!(x==24&&y==6&&z==24))out.dry_air.push_back({x,y,z,Block_Types::Air});
        }
        for(int x=18;x<=30;++x)for(int z=18;z<=30;++z){
            if(x==18||x==30||z==18||z==30){
                set(x,16,z,masonry(x,16,z));
                if((x==18||x==30)&&(z==18||z==30))
                    for(int y=17;y<=20;++y)set(x,y,z,masonry(x,y,z));
            }
        }
        set(24,8,18,Block_Types::Mossy_Stone); // faint visual hint to mine inward
        set(24,17,24,Block_Types::Sea_Lantern);
        out.chests.push_back({24,6,24,Block_Types::Chest});
        out.secret_chests.push_back({24,6,24,Block_Types::Chest});
    }
    void approach(){
        // Broad south-facing processional corridor, flanked by arches.
        for(int z=32;z<=43;++z)for(int x=22;x<=26;++x){
            set(x,4,z,masonry(x,4,z));
            for(int y=5;y<=9;++y)set(x,y,z,Block_Types::Water);
        }
        for(int z:{34,40})for(int x:{20,28}){
            for(int y=5;y<=11;++y)set(x,y,z,masonry(x,y,z));
            set(x,12,z,Block_Types::Stone_Slab);
        }
        for(int x=21;x<=27;++x)for(int z:{34,40})
            if(!ruin || pattern(seed,x,12,z)%3u!=0)set(x,12,z,masonry(x,12,z));
    }
    void exterior(){
        for(int x:{8,40})for(int z:{8,40}){
            for(int y=5;y<=19;++y){
                if(ruin && y>10 && pattern(seed,x,y,z)%3u==0)continue;
                set(x,y,z,masonry(x,y,z));
            }
            if(!ruin)set(x,20,z,Block_Types::Sea_Lantern);
        }
        for(int x=7;x<=41;++x)for(int z=7;z<=41;++z){
            if(x>=17&&x<=31&&z>=17&&z<=31)continue;
            if((x>=8&&x<=16&&z>=18&&z<=30) ||
               (x>=32&&x<=40&&z>=18&&z<=30))continue;
            const auto h=pattern(seed,x,13,z);
            if(h%101u==0){
                set(x,5,z,Block_Types::Coral_Brain);
                if(h%2u)set(x,6,z,Block_Types::Sea_Grass);
            }
            if(ruin && (x<18||x>30) && h%83u==0)
                set(x,5,z,masonry(x,5,z));
        }
    }
    void survey_station(){
        using B=Block_Types;
        out.survey=true;
        // Raised, flooded gallery with a bend before its sampling chest.
        // The passage is continuous from open ocean to the chest; there are
        // no fake air pockets and no door that could trap a player inside.
        fill(17,2,10,31,4,35,B::Wet_Stone);
        fill(17,5,10,31,11,35,B::Water);
        for(int z=12;z<=31;++z){
            for(int x:{20,28})for(int y=5;y<=10;++y)
                set(x,y,z,masonry(x,y,z));
            for(int x=20;x<=28;++x)set(x,10,z,masonry(x,10,z));
        }
        for(int x=20;x<=28;++x)for(int y=5;y<=10;++y){
            set(x,y,12,masonry(x,y,12));set(x,y,31,masonry(x,y,31));
        }
        // Mouth at the south; offset gap in the baffle at z=19.
        fill(23,5,31,25,8,31,B::Water);
        fill(21,5,19,25,9,19,B::Deep_Stone);
        for(int z:{15,22,29}){
            for(int x:{19,29})for(int y=5;y<=11;++y)set(x,y,z,B::Mossy_Stone);
        }
        // Sea lanterns mark the entrance and final chamber. The entrance
        // block is above the roof, and the interior one is off the swim path.
        set(24,11,30,B::Prismarine_Bricks);set(24,12,30,B::Sea_Lantern);
        set(22,5,14,B::Dark_Prismarine);set(22,6,14,B::Sea_Lantern);
        for(int x:{18,30})for(int z:{12,33}){
            set(x,5,z,B::Coral_Tube);
            if(pattern(seed,x,6,z)&1u)set(x,6,z,B::Sea_Grass);
        }
        out.chests.push_back({24,5,14,B::Chest});
    }
    void salvage_halls(){
        using B=Block_Types;
        // Added under the unused northern foundation only. Roof stays the
        // original y=4 stone except for the two three-wide entry shafts.
        fill(9,0,7,19,3,16,B::Wet_Stone);
        fill(29,0,7,39,3,16,B::Dark_Prismarine);
        fill(19,0,9,29,3,15,B::Deep_Stone);
        fill(10,1,8,18,3,15,B::Water);
        fill(30,1,8,38,3,15,B::Water);

        // Two counter-facing bends in the crosspass. There is no timed door
        // on escape; the loot nook is behind the central turn, not visible
        // from either access shaft. Nothing here writes Air to the seabed.
        fill(19,1,10,24,3,12,B::Water);
        fill(22,1,10,27,3,14,B::Water);
        fill(27,1,12,29,3,14,B::Water);
        fill(24,1,15,26,3,15,B::Water);
        for(int x:{12,36}){
            fill(x-1,1,15,x+1,8,17,B::Water);
            fill(x-1,5,18,x+1,8,18,B::Water);
        }
        // Head-height lights on the old foundations guide swimmers to each
        // exit from both floors. Colored wall linings distinguish the halls.
        for(int x:{12,36}){
            set(x-2,5,18,B::Sea_Lantern);set(x+2,5,18,B::Sea_Lantern);
            set(x-2,2,16,B::Sea_Lantern);set(x+2,2,16,B::Sea_Lantern);
        }

        // Western Amber Cut: capped wall seam above sample plinths and
        // an unobstructed 3-block path past it.
        fill(10,1,7,18,3,7,B::Dark_Prismarine);
        for(int x:{11,16})fill(x,1,8,x,3,8,B::Prismarine_Bricks);
        for(int x:{13,14,15}){set(x,2,7,B::Amber_Resin);set(x,0,9,B::Prismarine_Bricks);}
        set(10,2,11,B::Sea_Lantern);set(18,2,9,B::Sea_Lantern);
        for(int z=9;z<=14;++z)set(12,0,z,B::Wet_Stone);

        // Eastern Tide Gallery: cool bands and recessed prismarine stacks,
        // sufficiently separated for free swimming around both rows.
        for(int x:{31,34,37}){
            set(x,1,8,B::Prismarine_Bricks);set(x,2,8,B::Prismarine);
            set(x,2,7,B::Sea_Lantern);
        }
        for(int z:{10,13})set(38,1,z,B::Prismarine_Bricks);
        for(int z=9;z<=14;++z)set(36,0,z,B::Prismarine);
        set(30,2,11,B::Sea_Lantern);set(37,2,14,B::Sea_Lantern);
        set(22,3,10,B::Sea_Lantern);set(27,3,14,B::Sea_Lantern);

        // Recessed dead-end reward with an open water square over the lid.
        // Separate marker keeps the existing three chests and loot exactly.
        set(24,3,15,B::Dark_Prismarine);set(26,3,15,B::Dark_Prismarine);
        set(25,3,15,B::Sea_Lantern);
        const Ocean_Block cache{25,1,15,B::Chest};
        out.chests.push_back(cache);
        out.salvage_chests.push_back(cache);
    }

    Ocean_Layout finish(){
        // Chest markers win over decoration, never duplicate positions.
        for(const auto& c:out.chests)set(c.x,c.y,c.z,c.type);
        constexpr int T=Ocean_Layout::tile_size,C=Ocean_Layout::tile_count;
        out.blocks.reserve(15000);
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
Ocean_Layout make_ocean_layout(uint32_t seed,bool ruin,bool salvage_halls){
    Builder b(seed,ruin);
    b.foundations();b.side_wing(8,16);b.side_wing(32,40);
    b.approach();b.exterior();b.sealed_reliquary();
    if(salvage_halls&&!ruin)b.salvage_halls();
    return b.finish();
}

Ocean_Layout make_ocean_survey(uint32_t seed){
    Builder b(seed,false);
    b.survey_station();
    return b.finish();
}
