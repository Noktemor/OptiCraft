#include "world/crafting/Soil_Compaction.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <array>
using B=Block_Types;namespace fs=std::filesystem;
static void ck(bool ok,const char*m){if(!ok)throw std::runtime_error(m);}
static constexpr B glass=B(260),gate=B(266);
static constexpr std::array<B,8> covers{B::Stone,B::Stone_Slab,B::Stone_Stairs,glass,B::Nether_Brick_Fence,gate,B::Torch,B::Air};
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=fs::path(argv[2]);const std::string mode=argv[1];
    for(size_t i=0;i<covers.size();++i)ck(Soil_Compaction::cover(covers[i])==(i<5),"material predicate");
    if(mode=="native"){std::cout<<"PASS stone/slab/stair/glass/fence, gate/torch/air material controls\n";return 0;}
    World_File f(root/"world.json");World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    if(mode=="verify"){
        Chunk_Block_Grid b;ck(f.load_chunk(0,0,0,key,b),"section");
        for(size_t i=0;i<covers.size();++i){const int x=3+3*int(i);ck(b.get(x,6,8)==(i<5?B::Dirt:B::Tamped_Path),"path material outcome");ck(b.get(x,7,8)==covers[i],"cover preserved");}
        ck(b.get(16,6,20)==B::Dirt&&b.get(16,7,20)==B::Stone_Slab,"path placed beneath existing partial cover");
        std::cout<<"PASS five covered paths changed, three controls intact, late path under slab changed\n";return 0;
    }
    ck(mode=="seed"&&fs::create_directories(root),"fresh");World_Settings s;s.name="Path Cover";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=7;s.player_z=16.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    for(size_t i=0;i<covers.size();++i)grid.set(3+3*int(i),6,8,B::Tamped_Path);
    grid.set(16,7,20,B::Stone_Slab);ck(f.save_chunk(0,0,0,key,grid)&&f.flush_chunks(key),"section");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
