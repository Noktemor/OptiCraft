#include "mobs/Mobs_Update.h"
#include "mobs/Owned_Animal_Save.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "world/blocks/Wool_Carpet.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>
#include <map>
#include <stdexcept>
using B=Block_Types;using K=Aquatic::Kind;using Records=std::map<std::string,Pet_Save::Record>;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Pet_Save::Record animal(const char* name,glm::vec3 p,B carpet=B::Air,bool baby=false){
    Pet_Save::Record r;r.kind=K::Llama;r.position=p;r.health=20;r.state.tamed=true;r.llama_strength=1;r.llama_carpet=carpet;r.custom_name=name;if(baby)r.state.baby=Pets::grow_ticks;return r;
}
static Records decode(std::istream& in){
    Records r;ck(Owned_Animal_Save::read_all(in,[&](const Pet_Save::Record& p){if(p.kind==K::Llama)r.emplace(p.custom_name,p);},[](auto const&){}),"owned records");return r;
}
static Records saved(Mobs_Update& m){std::ostringstream out;m.save_pets(out);std::istringstream in(out.str());return decode(in);}
static void native(){
    unsigned count=0;
    for(unsigned raw:{412u,413u,1140u,1141u,1142u,1143u,1144u,1145u,1146u,1147u,1148u,1149u,1150u,1151u,1152u,1153u}){
        const auto cloth=B(raw);ck(Wool_Carpet::is(cloth),"all palette IDs");
        Mobs_Update m;std::ostringstream out;out<<Pet_Save::magic<<'\n';
        Pet_Save::write(out,animal("Eligible",{8.5f,7,8.5f}));Pet_Save::write(out,animal("Baby",{14.5f,7,8.5f},B::Air,true));Pet_Save::write(out,animal("Occupied",{20.5f,7,8.5f},B(412)));
        std::istringstream in(out.str());ck(m.load_pets(in),"actual pet owners");
        auto refuse=[&](glm::ivec3 p,Item_Stack s){auto before=s;ck(!m.equip_mount_gear_in_cell(p,s)&&s.count==before.count&&Item_Stack_Transfer::same(s,before),"refused exact physical source");};
        Item_Stack named{cloth,3};named.custom_name="Named carpet";refuse({8,7,8},named);refuse({14,7,8},{cloth,3});refuse({20,7,8},{cloth,3});refuse({29,30,29},{cloth,3});
        Item_Stack stack{cloth,3};ck(m.equip_mount_gear_in_cell({8,7,8},stack)&&stack.type==cloth&&stack.count==2,"one unit consumed");
        refuse({8,7,8},{cloth,2});refuse({8,7,8},{B(413),2});
        const auto records=saved(m);
        ck(records.at("Eligible").llama_carpet==cloth&&records.at("Baby").llama_carpet==B::Air&&records.at("Occupied").llama_carpet==B(412),"exact record state");++count;
    }
    std::cout<<"PASS "<<count<<" colors, six refusals per color, physical stack remainder and saved ownership.\n";
}
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");if(argc==1){native();return 0;}
    ck(argc==3,"arguments");const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);auto key=g->get_storage_key();
    if(mode=="seed"){
        ck(std::filesystem::create_directories(root),"fresh world");World_Settings s;s.name="Llama carpet dispenser";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.difficulty=0;s.has_player_position=true;s.player_x=10.5f;s.player_y=7;s.player_z=13.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
        for(int x=12;x<=15;++x)for(int z=6;z<=10;++z)for(int y=7;y<=11;++y)if(x==12||x==15||z==6||z==10)b.set(x,y,z,B::Stone);
        ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"floor and lane");
        std::ofstream out(root/"pets_superflat.txt");out<<Pet_Save::magic<<'\n';Pet_Save::write(out,animal("Eligible",{13.5f,7,8.5f}));Pet_Save::write(out,animal("Occupied",{22.5f,7,19.5f},B(412)));Pet_Save::write(out,animal("Baby",{25.5f,7,19.5f},B::Air,true));ck(bool(out),"pet seed");
    }else{
        std::ifstream in(root/"pets_superflat.txt");auto r=decode(in);ck(r.at("Eligible").llama_carpet==B(1150)&&r.at("Occupied").llama_carpet==B(412)&&r.at("Baby").llama_carpet==B::Air,"saved colors exact");
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(10,7,13);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(mode=="seed"){
        ck(w.set_block_world(12,7,8,B::Copper_Dispenser,1),"dispenser");auto* e=w.get_block_entity(12,7,8);ck(e,"block entity");e->slots[0]={B(1150),3};ck(w.save_all(),"saved");
    }else{
        auto* e=w.get_block_entity(12,7,8);ck(e&&e->slots[0].type==B(1150)&&e->slots[0].count==2,"exact two remaining");
        std::cout<<"PASS saved llama carpet and original stack remainder=2, controls intact.\n";
    }
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
