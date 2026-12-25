#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Glazed_Tiles.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Glazed orientation gallery";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension="superflat";s.game_mode="spectator";s.has_player_position=true;s.player_x=8.f;s.player_y=8.5f;s.player_z=14.f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    for(unsigned color=0;color<16;++color)for(unsigned q=0;q<4;++q){
        const int x=4+int(color%2)*4+int(q),z=3+int(color/2);
        c.set(x,6,z,B(Glazed_Tiles::first+color));c.set_meta(x,6,z,uint8_t(q));
    }
    // Four enlarged-facing samples at eye level, alongside the floor mosaic.
    for(unsigned q=0;q<4;++q)for(int y=7;y<9;++y){
        c.set(6+q,y,2,B(Glazed_Tiles::first+11));c.set_meta(6+q,y,2,uint8_t(q));
    }
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"section");
    std::cout<<"PASS disposable gallery, 64 oriented floor tiles and eight wall tiles.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
