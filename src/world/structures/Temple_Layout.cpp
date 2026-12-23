#include "world/structures/Temple_Layout.h"
#include "world/structures/Dry_Cistern.h"
#include "world/blocks/Sandstone_Set.h"
#include "world/structures/Dungeon_Regions.h"
#include "world/logic/Cauldron_Logic.h"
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
    std::vector<uint8_t> metadata; // allocate only for layouts with nonzero presets
    Temple_Layout out;
    uint32_t seed;
    bool ruin;
    explicit Builder(uint32_t s,bool r):seed(s),ruin(r){out.ruin=r;}
    static constexpr size_t index(int x,int y,int z){return (size_t(y)*W+size_t(z))*W+size_t(x);}
    void set(int x,int y,int z,Block_Types t,uint8_t meta=0){
        if(x<0||x>=W||y<0||y>=H||z<0||z>=W)return;
        const auto i=index(x,y,z);
        if(meta&&metadata.empty())metadata.resize(grid.size());
        if(!metadata.empty())metadata[i]=meta;
        grid[i]=uint16_t(t);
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
    void landmark_chest(int x,int y,int z,bool hidden=false){
        const Temple_Block c{x,y,z,Block_Types::Chest};out.chests.push_back(c);
        if(hidden)out.secret_chests.push_back(c);
        set(x,y,z,c.type);
    }
    void jungle_shrine(){
        using B=Block_Types;
        fill(17,2,17,31,5,31,B::Cobblestone);
        fill(17,6,17,31,14,31,B::Air);
        for(int y=6;y<=10;++y)for(int z=18;z<=30;++z)for(int x=18;x<=30;++x){
            if(x!=18&&x!=30&&z!=18&&z!=30)continue;
            if(z==30&&x>=23&&x<=25&&y<9)continue;
            set(x,y,z,pattern(seed,x,y,z)%3u==0?B::Cobblestone:B::Mossy_Stone);
        }
        fill(18,11,18,30,11,30,B::Mossy_Stone);
        fill(20,12,20,28,12,28,B::Cobblestone);
        fill(22,13,22,26,13,26,B::Mossy_Stone);
        fill(22,6,19,26,8,21,B::Mossy_Stone);
        fill(23,7,20,25,8,20,B::Air);
        set(24,9,20,B::Sun_Stone);
        set(24,6,22,B::Torch);
        landmark_chest(20,6,24);
        landmark_chest(24,7,20,true);
        for(int x:{18,30}) for(int z:{17,31})set(x,6,z,B::Fern);
    }
    void marsh_hut(){
        using B=Block_Types;
        for(int x:{20,28})for(int z:{21,28})fill(x,0,z,x,8,z,B::Mangrove_Log);
        fill(20,8,21,28,8,28,B::Mangrove_Planks);
        fill(20,9,21,28,11,28,B::Air);
        for(int y=9;y<=11;++y)for(int z=21;z<=28;++z)for(int x=20;x<=28;++x){
            if(x!=20&&x!=28&&z!=21&&z!=28)continue;
            if((z==28&&x>=23&&x<=25) || (y==10&&(x==20||x==28)&&z==24))continue;
            set(x,y,z,B::Mangrove_Planks);
        }
        fill(19,12,20,29,12,29,B::Spruce_Planks);
        fill(20,13,21,28,13,28,B::Spruce_Planks);
        fill(22,14,22,26,14,27,B::Spruce_Planks);
        for(int h=0;h<3;++h){
            fill(23,3,31-h,25,5+h,31-h,B::Mangrove_Planks);
            fill(23,6+h,31-h,25,9+h,31-h,B::Air);
        }
        set(22,9,22,B::Torch);landmark_chest(26,9,23);
        // A working station and water basin against the side wall leave the
        // center aisle and the route from the outside stair open.
        set(22,9,24,B::Alchemy_Station);
        set(21,9,24,Cauldron_Logic::block,Cauldron_Logic::water_full);
    }
    void snow_shelter(){
        using B=Block_Types;
        fill(19,2,19,29,4,30,B::Cobblestone);
        fill(19,5,19,29,5,30,B::Snow_Block);
        fill(20,6,20,28,10,29,B::Air);
        for(int y=6;y<=8;++y)for(int z=20;z<=29;++z)for(int x=20;x<=28;++x){
            if(x!=20&&x!=28&&z!=20&&z!=29)continue;
            if(z==29&&x>=23&&x<=25&&y<8)continue;
            set(x,y,z,B::Snow_Block);
        }
        for(int z=20;z<=29;++z)for(int x=20;x<=28;++x)
            if(x==20||x==28||z==20||z==29)set(x,9,z,B::Snow_Block);
        fill(21,9,21,27,9,28,B::Snow_Block);
        fill(22,10,22,26,10,27,B::Snow_Block);
        fill(23,11,23,25,11,26,B::Snow_Block);
        fill(23,5,25,25,5,30,B::Spruce_Planks);
        set(22,6,23,B::Torch);
        landmark_chest(26,6,22);
    }
    void snow_refuge(){
        using B=Block_Types;
        using namespace Snow_Refuge;
        out.snow_refuge=true;
        // The same shelter keeps its original chest and upper shell. Its
        // foundation becomes an insulated lower room only for opted-in sites.
        fill(min_x,0,min_z,max_x,4,max_z,B::Deep_Stone);
        fill(20,1,20,28,3,29,B::Air);
        // Reface the low walls, without leaving water paths into the cellar.
        for(int z=min_z;z<=max_z;++z)for(int x=min_x;x<=max_x;++x)
            if(x==min_x||x==max_x||z==min_z||z==max_z)
                for(int y=1;y<=3;++y)
                    set(x,y,z,pattern(seed,x,y,z)%5u==0?B::Mossy_Stone:B::Cobblestone);
        // Side entrance: upright hatch is against the WEST edge, not across
        // the travel direction (the open shape uses the east-facing profile).
        for(int z=23;z<=26;++z){
            const int y=z-22;
            fill(hatch_x,y,z,hatch_x,7,z,B::Air);
            set(hatch_x,y-1,z,B::Deep_Stone);
            set(hatch_x,y,z,B::Spruce_Stairs,Block_Meta::facing_south);
        }
        set(hatch_x,hatch_y,hatch_z,hatch,Block_Meta::facing_east|8u);
        set(hatch_x,hatch_y,hatch_z+1,B::Spruce_Slab);
        // A single light beside the floor panel gives explorers a cue.
        set(22,6,27,lantern);

        // Quarantine annex: wood door to assist the patient, a high barred
        // window, and a wide corner outside with the remedy and brew stand.
        fill(24,1,20,24,3,23,B::Cobblestone);
        fill(24,1,23,28,3,23,B::Cobblestone);
        set(24,2,21,iron_bars);
        set(room_door_x,1,room_door_z,room_door,Block_Meta::facing_north);
        set(room_door_x,2,room_door_z,room_door,Block_Meta::facing_north|8u);
        set(patient_x,patient_y-1,patient_z,patient_floor);
        set(28,1,21,lantern);
        set(23,1,28,lantern);
        set(27,1,26,B::Alchemy_Station);
        landmark_chest(stash_x,stash_y,stash_z,true);
    }
    void forest_lodge(){
        using B=Block_Types;
        fill(18,2,19,30,4,30,B::Cobblestone);
        fill(18,5,19,30,5,30,B::Spruce_Planks);
        fill(18,6,19,30,12,30,B::Air);
        for(int y=6;y<=9;++y)for(int z=20;z<=28;++z)for(int x=18;x<=30;++x){
            if(x!=18&&x!=30&&z!=20&&z!=28)continue;
            if(z==28&&x>=23&&x<=25&&y<=8)continue;
            if(y==8&&(x==18||x==30)&&z>=23&&z<=25)continue;
            const bool corner=(x==18||x==30)&&(z==20||z==28);
            set(x,y,z,corner?B::Oak_Log:B::Spruce_Planks);
        }
        for(int climb=0;climb<4;++climb){
            fill(17+climb,10+climb,19,18+climb,10+climb,30,B::Spruce_Planks);
            fill(30-climb,10+climb,19,31-climb,10+climb,30,B::Spruce_Planks);
            if(climb<3){
                fill(19+climb,10+climb,20,29-climb,10+climb,20,B::Oak_Log);
                fill(19+climb,10+climb,28,29-climb,10+climb,28,B::Oak_Log);
            }
        }
        fill(21,14,19,27,14,30,B::Spruce_Planks);
        set(24,6,21,B::Torch);
        landmark_chest(20,6,22);landmark_chest(28,6,26);
        // A two-wide stair starts by the back wall. The repair bench sits
        // under the floor, leaving both original supply chests in place.
        fill(21,0,22,27,0,27,B::Cobblestone);
        fill(21,1,22,27,4,27,B::Cobblestone);
        fill(22,1,23,26,4,26,B::Air);
        for(int z=22;z<=25;++z){
            const int y=26-z;
            fill(23,y, z,24,6,z,B::Air);
            fill(23,y-1,z,24,y-1,z,B::Cobblestone);
            for(int x:{23,24})set(x,y,z,B::Spruce_Stairs,Block_Meta::facing_north);
        }
        // Two freestanding lights make the entrance and landing readable.
        set(22,1,25,B::Torch);
        set(25,6,21,B::Torch);
        set(26,1,25,B::Crafting_Table);
        set(26,1,26,B::Anvil);
        landmark_chest(25,1,26,true);
    }
    void heathwatch(){
        using B=Block_Types;
        // Terraced signal court below a two-floor ridge hall. Clearing the
        // footprint creates sight lines even when the rear cuts into a slope.
        fill(8,6,9,40,18,37,B::Air);
        fill(21,6,37,27,12,43,B::Air);
        for(int z=9;z<=37;++z)for(int x=8;x<=40;++x){
            const auto h=pattern(seed,x,5,z);
            const auto p=(x==8||x==40||z==9||z==37||((x>=22&&x<=26)&&z>=26))?B::Deep_Stone:
                         (h%11==0?B::Mossy_Stone:B::Cobblestone);
            set(x,5,z,p);set(x,4,z,B::Cobblestone);
            fill(x,1,z,x,3,z,B::Deep_Stone);
        }
        fill(21,1,38,27,5,43,B::Cobblestone);
        fill(23,5,38,25,5,43,B::Deep_Stone);
        // Exterior cut stone footing, high ridge-wall and open south court.
        for(int y=6;y<=11;++y)for(int z=9;z<=36;++z)for(int x=8;x<=40;++x){
            if(x!=8&&x!=40&&z!=9&&z!=36)continue;
            const int top=z>=29?8:11;
            if(y>top|| (z==36&&x>=22&&x<=26&&y<=8) ||
                (x==8&&z>=31&&z<=33&&y<=8)||(x==40&&z>=22&&z<=24&&y<=8))continue;
            const bool pier=(x+z)%6==1 || ((x==8||x==40)&&(z==9||z==36));
            set(x,y,z,pier?B::Deep_Stone:(y==7?B::Sun_Stone:brick(x,y,z)));
        }
        for(int x:{10,14,18,21,27,30,34,38})set(x,9,36,B::Deep_Stone);
        for(int x:{21,27}) {
            fill(x,2,36,x,12,37,B::Deep_Stone);
            set(x,12,36,B::Sun_Stone);
        }
        fill(21,10,36,27,10,37,B::Deep_Stone);
        fill(22,11,36,26,11,37,B::Spruce_Planks);
        // Diagonal-looking floor pattern in the sunken open-air court, open center.
        for(int z=30;z<=35;++z)for(int x=12;x<=36;++x){
            if((x-z+48)%7==0)set(x,5,z,B::Sun_Stone);
            if((x+z)%9==0)set(x,5,z,B::Mossy_Stone);
        }
        for(int x:{14,34})for(int z:{32,34}){
            set(x,6,z,B::Deep_Stone);set(x,7,z,B::Stone_Slab);
        }
        // Lower hall is roofed everywhere except its central approach. West
        // and east cage rooms have turned passageways away from the lit court.
        fill(9,11,10,39,11,29,B::Spruce_Planks);
        fill(21,11,21,27,11,28,B::Air);
        fill(8,6,29,40,10,29,B::Deep_Stone);
        fill(22,6,29,26,9,29,B::Air);
        for(int x:{11,37})fill(x,6,29,x+1,8,29,B::Air);
        for(int x:{12,36})for(int z:{26,28,32}){
            set(x+(x<24?2:-2),6,z,B::Torch);
        }
        for(int x:{10,38})for(int z:{11,20,25}){
            fill(x,6,z,x,10,z,B::Deep_Stone);
        }
        for(int sign:{-1,1}){
            const int wall=24+sign*5;
            fill(wall,6,10,wall,10,21,B::Deep_Stone);
            const int a=sign<0?9:wall,b=sign<0?wall:39;
            fill(a,6,21,b,10,21,B::Deep_Stone);
            const int gate=24+sign*9;
            fill(gate,6,21,gate+1,8,21,B::Air);
            const int baffle0=sign<0?15:28,baffle1=sign<0?20:33;
            fill(baffle0,6,19,baffle1,10,19,B::Deep_Stone);
            const Temple_Block cage{24+sign*8,6,15,B::Dungeon_Spawner};
            out.spawners.push_back(cage);
            for(int x:{24+sign*11,24+sign*13})for(int z:{11,17})
                set(x,10,z,B::Blackglass);
        }
        // The only climb needed for the beacon loft is six ordinary full
        // block jumps. Each tread offers clear 2+ block headroom.
        for(int z=21;z<=26;++z){
            const int y=32-z;
            fill(22,6,z,26,y,z,B::Deep_Stone);
            fill(22,y,z,26,y,z,B::Spruce_Planks);
            fill(22,y+1,z,26,18,z,B::Air);
        }
        // Open parapet walk on both sides of the covered northern signal room.
        for(int x:{16,32}){
            fill(x,12,12,x,16,19,B::Deep_Stone);
            set(x,17,12,B::Sun_Stone);set(x,17,19,B::Sun_Stone);
        }
        fill(16,12,10,32,16,10,B::Deep_Stone);
        for(int x:{19,29})for(int z:{13,18}){
            fill(x,12,z,x,16,z,B::Spruce_Planks);
            set(x+(x<24?1:-1),12,z,B::Torch);
        }
        for(int z=10;z<=19;++z)for(int x=15;x<=33;++x){
            set(x,17,z,((x==15||x==33||z==10||z==19)?B::Deep_Stone:
                        ((x+z)%5==0?B::Blackglass:B::Spruce_Planks)));
        }
        fill(20,18,11,28,18,18,B::Spruce_Planks);
        for(int x=9;x<=39;++x)if((x<20||x>28)&&x%2==0)set(x,12,29,B::Deep_Stone);
        landmark_chest(12,6,27);
        landmark_chest(36,6,26);
        // Behind a stepped baffle; approach from the east side of the cage.
        fill(36,6,11,36,8,12,B::Deep_Stone);
        set(35,5,12,B::Blackglass);
        landmark_chest(35,6,12,true);
        // Raised beacon-map station. Top remains clear for the lid.
        set(24,11,12,B::Sun_Stone);
        landmark_chest(24,12,12,true);
    }
    void dry_cistern(){
        using B=Block_Types;
        namespace D=Dry_Cistern;
        constexpr auto sand=Sandstone_Set::types[0],smooth=Sandstone_Set::types[1];
        constexpr auto carved=Sandstone_Set::types[2],rust=Sandstone_Set::types[5];
        constexpr auto rust_smooth=Sandstone_Set::types[6],rust_carved=Sandstone_Set::types[7];
        // The exposed terraces read as a low reservoir and work yard.
        // Full stone backing catches every tested +/-3 natural slope without
        // leaving a floating facade, and the porch is explicitly cleared.
        fill(D::min_x,0,D::min_z,D::max_x,2,D::max_z,sand);
        fill(D::min_x,3,D::min_z,D::max_x,D::ground_y,D::max_z,sand);
        fill(D::min_x,6,D::min_z,D::max_x,D::max_y,D::max_z,B::Air);
        for(int z=11;z<=37;++z)for(int x=11;x<=37;++x){
            const auto h=pattern(seed,x,5,z);
            set(x,5,z,(h%13u==0u)?rust_smooth:smooth);
        }
        for(int x=11;x<=37;++x){
            fill(x,6,11,x,8,11,x%5==0?rust:sand);
            if(x<20||x>28||x==22||x==26)set(x,6,37,rust_smooth);
        }
        for(int z=11;z<=37;++z){
            fill(11,6,z,11,8,z,z%4==0?rust:sand);
            if(z<=26||z>=32)fill(37,6,z,37,7,z,sand);
        }
        // South porch and three low pilasters. No symmetric tower or apex.
        fill(22,5,35,26,5,38,rust_smooth);
        fill(21,6,36,22,8,36,smooth);
        fill(26,6,36,27,9,36,smooth);
        set(21,9,36,carved);set(27,10,36,rust_carved);
        fill(12,6,14,16,9,14,sand); // wind shelter
        fill(12,6,15,12,9,24,sand);
        fill(12,10,14,17,10,25,rust_smooth);
        fill(14,6,17,14,6,18,B::Crafting_Table);
        // Dry feeder troughs with exposed bottom two tones. Wall remains
        // walkable at two breaks; the actual access is the central spillway.
        for(int z=24;z<=34;++z){
            set(15,4,z,rust_smooth);set(15,5,z,B::Air);
            set(16,5,z,carved);
        }
        for(int x=27;x<=34;++x){
            set(x,4,31,rust);set(x,5,31,B::Air);set(x,5,32,rust_smooth);
        }
        fill(34,6,24,34,8,27,sand);
        fill(35,6,25,35,7,27,carved);
        fill(30,6,20,33,6,20,rust_carved);
        // Slate stair treads follow the open dry spillway in one-block
        // steps from the workshop floor to the cistern floor.
        for(int z=25;z<=28;++z){
            const int tread=z-24;
            fill(23,tread,z,25,tread,z,(z&1)?rust_smooth:smooth);
            fill(23,tread+1,z,25,12,z,B::Air);
            set(22,6,z,carved);set(26,6,z,rust_carved);
        }
        fill(23,1,22,25,1,24,rust_smooth);
        fill(23,2,22,25,12,24,B::Air);
        // Lower chamber excavated inside the foundation, with solid roof y5
        // but a readable door opening at the end of the open spillway.
        fill(19,1,13,29,1,21,rust_smooth);
        fill(19,2,13,29,4,20,B::Air);
        fill(21,2,21,23,4,21,carved);
        fill(25,2,21,27,4,21,carved);
        set(D::door.x,D::door.y,D::door.z,D::metal_door,D::door_lower);
        set(D::door.x,D::door.y+1,D::door.z,D::metal_door,D::door_upper);
        set(D::door.x,4,D::door.z,rust_carved);
        // A floor-mounted lever adjacent to the lower half provides stock
        // direct power. The niche is too short to bypass the shut iron gate.
        set(D::lever.x,D::lever.y,D::lever.z,B::Lever,D::lever_floor);
        set(D::lever.x,D::lever.y,D::lever.z-1,sand);
        set(23,2,20,B::Torch);
        set(28,2,14,B::Torch);
        // A dry splash wall screens the stash from the barrel-width
        // aperture in the iron door. Two full-width side walks go around
        // it after entering; no global door/raycast behavior is changed.
        fill(D::baffle_min_x,2,D::baffle_z,D::baffle_max_x,4,D::baffle_z,smooth);
        fill(D::baffle_min_x,2,D::baffle_z,D::baffle_max_x,2,D::baffle_z,rust_smooth);
        set(24,3,D::baffle_z,carved);
        set(21,2,D::baffle_z-1,B::Torch);
        for(int z:{14,18}){
            fill(20,2,z,20,4,z,rust);
            fill(28,2,z,28,4,z,carved);
        }
        fill(22,2,13,26,2,13,rust_carved);
        set(D::treasure.x,1,D::treasure.z,carved);
        landmark_chest(D::treasure.x,D::treasure.y,D::treasure.z,true);
        landmark_chest(D::supplies.x,D::supplies.y,D::supplies.z);
    }
    Temple_Layout finish(){
        // Last-write-wins markers: later facade/rubble must never overwrite loot.
        for(const auto& c:out.chests)set(c.x,c.y,c.z,c.type);
        for(const auto& c:out.spawners)set(c.x,c.y,c.z,c.type);
        for(const auto& h:out.hazards)set(h.x,h.y,h.z,h.type);
        constexpr int T=Temple_Layout::tile_size,C=Temple_Layout::tile_count;
        out.blocks.reserve(18000);
        for(int tz=0;tz<C;++tz)for(int tx=0;tx<C;++tx){
            out.tile_offsets[size_t(tz*C+tx)]=uint32_t(out.blocks.size());
            for(int y=0;y<H;++y)
              for(int z=tz*T;z<std::min(W,(tz+1)*T);++z)
                for(int x=tx*T;x<std::min(W,(tx+1)*T);++x){
                    const auto type=grid[index(x,y,z)];
                    if(type!=untouched){
                        const uint8_t meta=metadata.empty()?0:metadata[index(x,y,z)];
                        out.blocks.push_back({x,y,z,Block_Types(type),meta});
                    }
                }
        }
        out.tile_offsets.back()=uint32_t(out.blocks.size());
        return std::move(out);
    }
};
}

Temple_Layout make_temple_layout(uint32_t seed,bool ruin,Temple_Kind kind,bool snow_refuge){
    Builder b(seed,ruin);
    b.out.kind=kind;
    switch(kind){
        case Temple_Kind::JungleShrine:b.jungle_shrine();break;
        case Temple_Kind::MarshHut:b.marsh_hut();break;
        case Temple_Kind::SnowShelter:b.snow_shelter();if(snow_refuge)b.snow_refuge();break;
        case Temple_Kind::ForestLodge:b.forest_lodge();break;
        case Temple_Kind::Heathwatch:b.heathwatch();break;
        case Temple_Kind::DryCistern:b.dry_cistern();break;
        case Temple_Kind::Legacy:if(ruin)b.broken_ruins();else b.sanctuary();break;
    }
    return b.finish();
}
