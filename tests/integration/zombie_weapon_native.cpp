#include "entities/hostile/Zombie_Weapon.h"
#include "core/game/Difficulty_Rules.h"
#include "entities/items/Dropped_Item.h"
#include "entities/hostile/Hostile_Mob.h"
#include "mobs/Wild_Mob_Save.h"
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
    const auto root=std::filesystem::path(argv[1]);ck(std::filesystem::create_directory(root),"root");
    World_File f(root/"world.json");World_Settings st;st.seed=31337;st.generation_algorithm=9;st.dimension="superflat";ck(f.save(st),"settings");
    auto g=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"floor");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    for(int n=0;n<1500&&!w.is_chunk_loaded(0,0,0);++n){w.update_player_position(12,7,12);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");

    namespace Z=Zombie_Weapon;namespace D=Difficulty_Rules;
    for(int difficulty:{D::peaceful,D::easy,D::normal,D::hard}){
        unsigned armed=0,swords=0;
        for(unsigned r=0;r<100;++r)for(unsigned v=0;v<3;++v){
            const auto type=Z::natural(r,v,difficulty);armed+=type!=B::Air;swords+=type==Z::iron_sword;
        }
        const unsigned chance=difficulty==D::peaceful?0:difficulty==D::hard?5:1;
        ck(armed==3*chance&&swords==chance,"equipment weighting and difficulty");
    }
    for(int loot=0;loot<4;++loot){unsigned count=0;for(unsigned n=0;n<10000;++n)count+=Z::natural_drop(n,loot);ck(count==850u+100u*loot,"natural drop probability");}
    for(B weapon:{B::Air,Z::iron_sword,Z::iron_shovel}){
        Hostile_Mob mob(Hostile_Kind::Zombie,"weapon",{12.5f,7.f,12.5f},2,false);
        ck(mob.load_model(),"real zombie model");
        Mob_Equipment gear;if(weapon!=B::Air)gear.set(Mob_Equipment_Slot::MainHand,{weapon,1});
        mob.restore_equipment(std::move(gear));
        const float expect=Z::damage(mob.stats().attack_damage,weapon);
        ck(mob.attack_power()==expect,"actual weapon damage owner");
        const auto pose=mob.held_weapon_pose();
        ck(bool(pose)==(weapon!=B::Air)&&mob.weapon_visual_ready()==(weapon!=B::Air),"held model and joint loaded");
        if(pose){
            const auto at=glm::vec3((*pose)[3]);ck(glm::distance(at,mob.get_position())>.2f&&glm::distance(at,mob.get_position())<2.f,"grip near actual right arm");
            W::Record row;row.group=W::Group::Hostile;row.kind=unsigned(Hostile_Kind::Zombie);row.position=mob.get_position();row.hp=20;W::capture_equipment(row,*mob.equipment());
            std::stringstream doc;doc<<W::magic<<'\n';W::write(doc,row);
            W::Store store;store.load(doc);unsigned restored=0;
            store.each([&](const auto& r){Mob_Equipment e;ck(W::restore_equipment(r,e)&&e.get(Mob_Equipment_Slot::MainHand).type==weapon,"weapon codec");Hostile_Mob other(Hostile_Kind::Zombie,"restored",r.position,2,false);ck(other.load_model(),"reloaded model");other.restore_equipment(std::move(e));ck(other.weapon_visual_ready()&&other.attack_power()==expect,"restored grip and damage");++restored;});
            ck(restored==1,"one restored weapon");
        }
        Hostile_Context ctx;ctx.player_position={13.5f,7.f,12.5f};ctx.player_seen=true;ctx.player_targetable=true;
        int hit=0;for(int n=0;n<100&&!hit;++n){auto r=mob.update(.05f,w,ctx);hit=r.player_damage;}
        ck(hit==int(std::ceil(expect)),"real melee from held item");
        std::cout<<"PASS weapon "<<unsigned(weapon)<<" power "<<expect<<" landed "<<hit<<" HP, pose and save.\n";
    }
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
