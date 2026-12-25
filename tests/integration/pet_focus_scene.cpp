#include "mobs/Mobs_Update.h"
#include "mobs/Pet_Save.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/transport/Row_Boats.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <map>
#include <stdexcept>
#include <thread>
using B=Block_Types;using K=Hostile_Kind;using A=Aquatic::Kind;namespace W=Wild_Mob_Save;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr float y=705.f;
static constexpr glm::vec3 archer{8.5f,y,8.5f},player{22.5f,y,8.5f},wolf{20.5f,y,11.5f};
static W::Record enemy(K kind,glm::vec3 pos,const char* name){W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(kind);r.tier=2;r.position=pos;r.hp=kind==K::Skeleton?16:20;r.custom_name=name;return r;}
static Pet_Save::Record pet(A kind,bool sitting=false,bool leashed=false,bool baby=false){
    Pet_Save::Record r;r.kind=kind;r.position=wolf;r.health=Aquatic::get(kind).hp;r.state.tamed=true;r.state.sitting=sitting;r.custom_name="Guardian pet";
    if(baby)r.state.baby=Pets::grow_ticks;if(leashed)r.leash={Animal_Lead::Mode::Held,true,{}};return r;
}
static std::map<std::string,float> saved(std::istream& in){
    std::string line;ck(bool(std::getline(in,line))&&line=="OC_BOAT_ANIMALS_1","valid boat owners");
    std::map<std::string,float> hp;while(std::getline(in,line)){std::istringstream row(line);uint64_t id;W::Record r;
        ck(bool(row>>id)&&W::read(row,r,14),"exact seated actor");hp[r.custom_name]=r.hp;}return hp;
}
static std::map<std::string,float> saved(Mobs_Update& m){std::ostringstream out;m.save_boat_animals(out);std::istringstream in(out.str());return saved(in);}
static void native(Chunk_Manager& w){
    for(int mode=0;mode<7;++mode){
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        const auto a=Row_Boats::resident_seat(archer+glm::vec3(0,.18f,0),0);
        const auto z=Row_Boats::resident_seat(glm::vec3(21.0f,y+.18f,8.5f),0);
        std::ostringstream rows;rows<<"OC_BOAT_ANIMALS_1\n1 ";W::write(rows,enemy(K::Skeleton,a,"Far source"),14);rows<<"2 ";W::write(rows,enemy(K::Zombie,z,"Local decoy"),14);
        std::istringstream owners(rows.str());ck(mobs.load_boat_animals(&owners,[](uint64_t,glm::vec3){return true;}),"two real hostile actors");
        auto canine=pet(mode==6?A::Dog:A::Wolf,mode==3,mode==4,mode==5);
        std::ostringstream pets;pets<<Pet_Save::magic<<'\n';Pet_Save::write(pets,canine);std::istringstream pin(pets.str());ck(mobs.load_pets(pin),"same real tamed canine owner");
        const auto source=mobs.trace_archer_arrow(a+glm::vec3(2,.8f,0),{-1,0,0},3,0);
        ck(source.target&&source.domain==Archer_Target_Domain::Hostile,"far enemy contact identity");
        if(mode==0||mode==2){
            const auto eye=a+glm::vec3(2,.8f,0);ck(mobs.aim(eye,{-1,0,0},3)>=0,"actual target selection");
            Mob_Interact_Input input;input.left_click=input.block_targets_entity=input.survival=input.player.survival=true;
            input.eye=eye;input.look_dir={-1,0,0};input.player.position=eye;input.projectile_damage=1;input.uncredited_projectile=mode==2;
            (void)mobs.interact(input,drops);
            ck(saved(mobs).at("Far source")<16,"actual initial arrow damage");
        }else{
            const bool focused=mobs.focus_pet_target(source.target,true);
            ck(focused==(mode==1||mode==6),"only standing adult unleased pet accepts exact focus");
        }
        ck(!mobs.focus_pet_target(UINT64_MAX,true),"stale hostile identity not accepted");
        const auto initial=saved(mobs);Mob_Player_View view;view.position=player;view.overworld=false;view.natural_spawning=false;view.survival=true;view.night=true;view.sky_brightness=0;view.spawn_radius=32;
        const bool expected=mode==0||mode==1||mode==6;bool bitten=false;
        for(int n=0;n<200;++n){
            (void)mobs.update_tick(.05f,view,w,drops);
            const auto hp=saved(mobs);
            if(hp.at("Far source")<initial.at("Far source")){
                bitten=true;ck(hp.at("Local decoy")==initial.at("Local decoy"),"exact commanded source prioritized over nearby decoy");break;
            }
        }
        ck(bitten==expected,"far source bitten only after accepted owner focus");
        std::cout<<"PASS mode "<<mode<<" exact distant source "<<(bitten?"bitten":"untouched")<<'\n';
    }
}
int main(int argc,char**argv)try{
    ck(argc==3,"mode path");ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=fs::path(argv[2]);const std::string mode=argv[1];
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="verify"){
        World_Settings s;ck(f.load(s)&&s.player_vitals&&s.player_vitals->health<20&&s.player_vitals->health>0,"actual owner struck and survived");
        std::ifstream in(root/"boat_animals.txt");const auto hp=saved(in);ck(hp.contains("Far source")&&hp.at("Far source")==12,"real distant source bitten");
        std::ifstream pets(root/"pets.txt");std::string line;ck(bool(std::getline(pets,line))&&line==Pet_Save::magic,"pet saved");
        Pet_Save::Record p;ck(Pet_Save::read(pets,p)&&p.kind==A::Wolf&&p.state.tamed&&!p.state.sitting&&p.health>0,"same surviving defender");
        std::cout<<"PASS actual distant skeleton16->12 after real arrow hit, owner HP="<<s.player_vitals->health<<" wolf HP="<<p.health<<'\n';return 0;
    }
    ck(fs::create_directories(root),"fresh fixture");
    World_Settings s;s.name="Pet defender";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";
    s.game_mode="survival";s.difficulty=1;s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.day_time=.75f;
    s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Natural_Regeneration,false);
    s.player_vitals=Player_Vitals::State{20,18,0,0,0,0,0};ck(f.save(s),"settings");
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    if(mode=="seed"){
        const auto a=archer+glm::vec3(0,.18f,0);
        std::ofstream boats(root/"row_boats.txt");boats<<"OPTICRAFT_ROW_BOATS 3\n1 2\n"<<a.x<<' '<<a.y<<' '<<a.z<<" 0 0 1\n";ck(bool(boats),"source seat");
        std::ofstream actors(root/"boat_animals.txt");actors<<"OC_BOAT_ANIMALS_1\n1 ";W::write(actors,enemy(K::Skeleton,Row_Boats::resident_seat(a,0),"Far source"),14);ck(bool(actors),"source");
        std::ofstream pets(root/"pets.txt");pets<<Pet_Save::magic<<'\n';Pet_Save::write(pets,pet(A::Wolf));ck(bool(pets),"tamed wolf");
    }
    ck(f.save_chunk(0,22,0,key,b)&&f.flush_chunks(key),"floor");
    if(mode=="seed")return 0;
    ck(mode=="native","native");
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,22,0),"resident");native(w);return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
