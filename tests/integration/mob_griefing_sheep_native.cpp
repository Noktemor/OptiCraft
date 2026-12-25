#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=std::filesystem::path(argv[1]);ck(std::filesystem::create_directory(path),"fresh root");
    World_File f(path/"world.json");World_Settings s;s.generation_algorithm=9;s.seed=31337;s.dimension="superflat";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,7,z,B::Stone);
    for(int x:{8,20}){c.set(x,7,11,B::Grass);c.set(x+3,7,11,B::Grass);c.set(x+3,8,11,B::Tall_Grass);}
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"seed pasture");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_load_radius(1);w.set_vertical_radius(1);
    for(int n=0;n<1500&&!w.is_chunk_loaded(0,0,0);++n){w.update_player_position(14,8,12);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    for(bool enabled:{false,true}){
        const int x=enabled?20:8;
        std::stringstream input;input<<W::magic<<'\n';
        for(int i=0;i<2;++i){W::Record a;a.group=W::Group::Passive;a.kind=1;a.hp=8;a.position={x+.5f+3*i,8.f,11.5f};a.wool=false;a.wool_timer=.05f;a.fleece_color=9;a.custom_name=i?"plant":"ground";W::write(input,a);}
        Mobs_Update m;m.set_hostiles_enabled(false);m.load_wild(input);
        Mob_Player_View v;v.position={14,8,13};v.alive=false;v.overworld=false;v.natural_spawning=false;v.mob_griefing=enabled;
        Dropped_Item_Manager drops;
        for(int n=0;n<22;++n)m.update_tick(.05f,v,w,drops);
        std::stringstream out;m.save_wild(out);W::Store store;store.load(out);unsigned wool=0;
        store.each([&](const auto&r){if(r.custom_name=="plant"||r.custom_name=="ground"){ck(r.wool&&r.fleece_color==9,"wool restores without changing color");++wool;}});
        ck(wool==2,"two sheep");
        ck(w.get_block_world(x,7,11)==(enabled?B::Dirt:B::Grass),"turf respects rule");
        ck(w.get_block_world(x+3,8,11)==(enabled?B::Air:B::Tall_Grass),"plant respects rule");
        std::cout<<"PASS sheep mobGriefing="<<enabled<<" regrowth with corresponding terrain policy.\n";
    }
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
