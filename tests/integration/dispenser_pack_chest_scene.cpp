#include "mobs/Mobs_Update.h"
#include "mobs/Owned_Animal_Save.h"
#include "entities/player/Item_Stack_Transfer.h"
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
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
struct Records { std::map<std::string,Horse_Save::Record> horse;std::map<std::string,Pet_Save::Record> llama;};
static Records decode(std::istream& in){
    Records r;ck(Owned_Animal_Save::read_all(in,[&](const Pet_Save::Record& p){r.llama.emplace(p.custom_name,p);},[&](const Horse_Save::Record& p){r.horse.emplace(p.custom_name,p);}),"owned records");return r;
}
static Records saved(Mobs_Update& m){std::ostringstream out;m.save_pets(out);std::istringstream in(out.str());return decode(in);}
static Horse_Save::Record equine(const char* name,glm::vec3 p,Equine::Kind kind){
    Horse_Save::Record r;r.hp=20;r.position=p;r.custom_name=name;r.donkey=kind==Equine::Kind::Donkey;r.mule=kind==Equine::Kind::Mule;return r;
}
static Pet_Save::Record llama(const char* name,glm::vec3 p,uint8_t strength){
    Pet_Save::Record r;r.kind=Aquatic::Kind::Llama;r.position=p;r.health=20;r.state.tamed=true;r.llama_strength=strength;r.custom_name=name;return r;
}
static void empty(const std::vector<Item_Stack>& cargo,size_t count){ck(cargo.size()==count,"exact capacity");for(auto& s:cargo)ck(s.is_empty(),"fresh empty cargo");}
static void native(){
    Mobs_Update m;std::ostringstream out;out<<Pet_Save::magic<<'\n';
    Horse_Save::write(out,equine("Donkey",{6.5f,7,8.5f},Equine::Kind::Donkey));Horse_Save::write(out,equine("Mule",{12.5f,7,8.5f},Equine::Kind::Mule));
    Horse_Save::write(out,equine("Plain horse",{18.5f,7,8.5f},Equine::Kind::Horse));
    auto baby=equine("Baby mule",{24.5f,7,8.5f},Equine::Kind::Mule);baby.breeding.make_baby();Horse_Save::write(out,baby);
    auto occupied=equine("Occupied donkey",{6.5f,7,16.5f},Equine::Kind::Donkey);occupied.cargo.resize(15);occupied.cargo[4]={B::Wheat,3};occupied.cargo[4].custom_name="Owned crop";Horse_Save::write(out,occupied);
    for(unsigned n=1;n<=5;++n)Pet_Save::write(out,llama(("Llama "+std::to_string(n)).c_str(),{11.5f+float(n)*3,7,16.5f},uint8_t(n)));
    auto full=llama("Occupied llama",{6.5f,7,24.5f},2);full.cargo.resize(6);full.cargo[1]={B::Stone,4};Pet_Save::write(out,full);
    auto small=llama("Baby llama",{12.5f,7,24.5f},3);small.state.baby=Pets::grow_ticks;Pet_Save::write(out,small);
    std::istringstream in(out.str());ck(m.load_pets(in),"all owners");
    auto refuse=[&](glm::ivec3 p,Item_Stack s){auto before=s;ck(!m.equip_mount_gear_in_cell(p,s)&&s.count==before.count&&Item_Stack_Transfer::same(s,before),"refusal preserves source");};
    Item_Stack named{B::Chest,3};named.custom_name="Special chest";refuse({6,7,8},named);refuse({18,7,8},{B::Chest,3});refuse({24,7,8},{B::Chest,3});refuse({6,7,16},{B::Chest,3});refuse({6,7,24},{B::Chest,3});refuse({12,7,24},{B::Chest,3});refuse({30,30,30},{B::Chest,3});
    for(auto p:{glm::ivec3(6,7,8),glm::ivec3(12,7,8)}){Item_Stack chest{B::Chest,3};ck(m.equip_mount_gear_in_cell(p,chest)&&chest.count==2,"one chest equine");refuse(p,chest);}
    for(int n=1;n<=5;++n){glm::ivec3 p(11+n*3,7,16);Item_Stack chest{B::Chest,3};ck(m.equip_mount_gear_in_cell(p,chest)&&chest.count==2,"one chest llama");refuse(p,chest);}
    auto r=saved(m);empty(r.horse.at("Donkey").cargo,15);empty(r.horse.at("Mule").cargo,15);
    for(unsigned n=1;n<=5;++n)empty(r.llama.at("Llama "+std::to_string(n)).cargo,n*3);
    ck(r.horse.at("Plain horse").cargo.empty()&&r.horse.at("Baby mule").cargo.empty()&&r.llama.at("Baby llama").cargo.empty(),"ineligible unchanged");
    const auto owned=r.horse.at("Occupied donkey").cargo[4];ck(owned.type==B::Wheat&&owned.count==3&&owned.custom_name=="Owned crop"&&r.llama.at("Occupied llama").cargo[1].count==4,"occupied cargo intact");
    std::cout<<"PASS donkey/mule and five strengths; exact capacity, source remainder, fourteen refusals and old cargo.\n";
}
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");if(argc==1){native();return 0;}
    ck(argc==3,"arguments");const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);auto key=g->get_storage_key();
    if(mode=="seed"){
        ck(std::filesystem::create_directories(root),"fresh world");World_Settings s;s.name="Pack chest dispensers";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=7;s.player_z=14.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
        for(int a:{4,13,22})for(int x=a;x<=a+2;++x)for(int z=7;z<=9;++z)for(int y=7;y<=11;++y)if(x==a||x==a+2||z==7||z==9)b.set(x,y,z,B::Stone);
        ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"lanes");
        std::ofstream out(root/"pets_superflat.txt");out<<Pet_Save::magic<<'\n';Horse_Save::write(out,equine("Donkey",{5.5f,7,8.5f},Equine::Kind::Donkey));Horse_Save::write(out,equine("Mule",{14.5f,7,8.5f},Equine::Kind::Mule));Pet_Save::write(out,llama("Llama",{23.5f,7,8.5f},3));ck(bool(out),"seed records");
    }else{
        std::ifstream in(root/"pets_superflat.txt");auto r=decode(in);empty(r.horse.at("Donkey").cargo,15);empty(r.horse.at("Mule").cargo,15);empty(r.llama.at("Llama").cargo,9);
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16,7,14);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    for(int x:{4,13,22}){
        if(mode=="seed"){
            ck(w.set_block_world(x,7,8,B::Copper_Dispenser,1),"dispenser");auto* e=w.get_block_entity(x,7,8);ck(e,"entity");e->slots[0]={B::Chest,3};
        }else{
            auto* e=w.get_block_entity(x,7,8);ck(e&&e->slots[0].type==B::Chest&&e->slots[0].count==2,"exact remainder");
        }
    }
    if(mode=="seed")ck(w.save_all(),"dispenser save");else std::cout<<"PASS saved three empty packs 15/15/9 and two chests left in each dispenser.\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
