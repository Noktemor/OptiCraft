#include "entities/player/Item_Stack_Transfer.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Owned_Animal_Save.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <thread>
#include <stdexcept>
using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
struct Animals {
    std::map<std::string,W::Record> wild;
    std::map<std::string,Horse_Save::Record> pets;
};
static Animals decode(std::istream& w,std::istream& p){
    Animals a;W::Store store;store.load(w);store.each([&](const W::Record& r){if(!r.custom_name.empty())a.wild.emplace(r.custom_name,r);});
    ck(Owned_Animal_Save::read_all(p,[](auto const&){},[&](const Horse_Save::Record& r){a.pets.emplace(r.custom_name,r);}),"owned records");return a;
}
static Animals inspect(const Mobs_Update& m){
    std::ostringstream w,p;m.save_wild(w);m.save_pets(p);std::istringstream wi(w.str()),pi(p.str());return decode(wi,pi);
}
static void checked(const Animals& a){
    ck(a.wild.at("Adult pig").pig_saddle==W::Pig_Saddle::Worn,"adult pig saddle");
    ck(a.wild.at("Baby pig").pig_saddle==W::Pig_Saddle::None,"baby unchanged");
    ck(a.wild.at("Already saddled").pig_saddle==W::Pig_Saddle::Worn,"occupied unchanged");
    ck(a.pets.at("Tamed horse").armor==Horse_Barding::iron,"horse barding");
    ck(a.pets.at("Tamed donkey").armor==B::Air,"donkey blocked");
    ck(a.pets.at("Occupied horse").armor==Horse_Barding::diamond,"old armor unchanged");
    ck(a.wild.at("Wild horse").group==W::Group::Horse,"wild horse unchanged");
}
int main(int argc,char** argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode!="verify"){
        ck(std::filesystem::create_directories(root),"fresh world");World_Settings s;s.name="Mount gear";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.difficulty=0;s.has_player_position=true;s.player_x=10.5f;s.player_y=7.f;s.player_z=13.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
        // Narrow pig outlet; two-cell horse lane with room for full body.
        for(int y=7;y<=9;++y){b.set(4,y,8,B::Stone);b.set(6,y,8,B::Stone);b.set(5,y,7,B::Stone);b.set(5,y,9,B::Stone);}
        for(int x=13;x<=16;++x)for(int z=6;z<=10;++z)for(int y=7;y<=10;++y)
            if(x==13||x==16||z==6||z==10)b.set(x,y,z,B::Stone);
        ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"section");
        std::ofstream out(root/"wild_mobs_superflat.txt");out<<W::v11_magic<<'\n';
        auto pig=[&](const char* name,glm::vec3 p,bool baby,bool saddle){W::Record r;r.group=W::Group::Pig;r.hp=10;r.position=p;r.custom_name=name;if(baby)r.breeding.make_baby();if(saddle)r.pig_saddle=W::Pig_Saddle::Worn;W::write(out,r,11);};
        pig("Adult pig",{5.5f,7,8.5f},false,false);pig("Baby pig",{5.5f,7,19.5f},true,false);pig("Already saddled",{10.5f,7,19.5f},false,true);
        W::Record hw;hw.group=W::Group::Horse;hw.position={25.5f,7,19.5f};hw.hp=20;hw.custom_name="Wild horse";W::write(out,hw,11);ck(bool(out),"wild seed");out.close();
        std::ofstream pet(root/"pets_superflat.txt");pet<<Pet_Save::magic<<'\n';
        auto horse=[&](const char* name,glm::vec3 p,B armor,bool donkey){Horse_Save::Record r;r.hp=20;r.position=p;r.custom_name=name;r.armor=armor;r.donkey=donkey;Horse_Save::write(pet,r);};
        horse("Tamed horse",{14.5f,7,8.5f},B::Air,false);horse("Tamed donkey",{17.5f,7,19.5f},B::Air,true);horse("Occupied horse",{21.5f,7,19.5f},Horse_Barding::diamond,false);ck(bool(pet),"owned seed");
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(10,7,13);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(mode=="seed"){
        for(auto p:{glm::ivec3(4,7,8),glm::ivec3(13,7,8)}){
            ck(w.set_block_world(p.x,p.y,p.z,B::Copper_Dispenser,1),"dispenser");auto* e=w.get_block_entity(p.x,p.y,p.z);ck(e,"entity");e->slots[0]={p.x==4?B::Trail_Saddle:Horse_Barding::iron,1};
        }
        ck(w.save_all(),"owner save");return 0;
    }
    std::ifstream wi(root/"wild_mobs_superflat.txt"),pi(root/"pets_superflat.txt");ck(bool(wi)&&bool(pi),"wild and owned files");
    if(mode=="verify"){
        checked(decode(wi,pi));for(int x:{4,13}){auto* e=w.get_block_entity(x,7,8);ck(e&&e->slots[0].is_empty(),"exact consumed dispenser slot");}
        std::cout<<"PASS two mounted gear owners and unchanged controls with empty dispenser slots.\n";return 0;
    }
    Mobs_Update m;Dropped_Item_Manager drops;m.set_peaceful_mode(false);m.load_wild(wi);ck(m.load_pets(pi),"load pets");
    Mob_Player_View view;view.position={10.5f,7,13.5f};view.natural_spawning=false;for(int i=0;i<6;++i)m.update_tick(.05f,view,w,drops);
    const auto a=inspect(m);
    const auto cell=[](glm::vec3 p){return glm::ivec3(glm::floor(p));};
    const auto pig=cell(a.wild.at("Adult pig").position),horse=cell(a.pets.at("Tamed horse").position);
    auto reject=[&](glm::ivec3 pos,Item_Stack item){auto copy=item;ck(!m.equip_mount_gear_in_cell(pos,item)&&item.count==copy.count&&Item_Stack_Transfer::same(item,copy),"refusal preserves physical stack");};
    Item_Stack named{B::Trail_Saddle,1};named.custom_name="Special";reject(pig,named);
    named={Horse_Barding::iron,1};named.custom_name="Special";reject(horse,named);
    reject(cell(a.wild.at("Baby pig").position),{B::Trail_Saddle,1});reject(cell(a.wild.at("Already saddled").position),{B::Trail_Saddle,1});
    reject(cell(a.wild.at("Wild horse").position),{Horse_Barding::iron,1});reject(cell(a.pets.at("Tamed donkey").position),{Horse_Barding::iron,1});reject(cell(a.pets.at("Occupied horse").position),{Horse_Barding::iron,1});
    reject({29,25,29},{B::Trail_Saddle,1});
    Item_Stack saddle{B::Trail_Saddle,1},armor{Horse_Barding::iron,1};ck(m.equip_mount_gear_in_cell(pig,saddle)&&saddle.is_empty(),"equip pig");ck(m.equip_mount_gear_in_cell(horse,armor)&&armor.is_empty(),"equip horse");checked(inspect(m));
    reject(pig,{B::Trail_Saddle,1});reject(horse,{Horse_Barding::gilded,1});
    std::cout<<"PASS physical pig/horses, ten denials preserve stacks, two equipped records.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
