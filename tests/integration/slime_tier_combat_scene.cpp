#include "mobs/Mobs_Update.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <thread>
#include <stdexcept>
using B=Block_Types;using K=Hostile_Kind;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Wild_Mob_Save::Record slime(unsigned tier,glm::vec3 at){
    Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(K::Slime);r.tier=tier;r.position=at;r.hp=hostile_stats(K::Slime,tier).max_health;return r;
}
static void native(Chunk_Manager& w){
    for(unsigned tier=0;tier<3;++tier)for(bool seated:{false,true}){
        if(seated&&tier==2)continue;
        Hostile_Mob m(K::Slime,"contact",{18.5f,7,18.5f},tier,false);
        ck(m.load_model(),"actual slime model");
        if(seated)ck(m.seat_in_boat(1,{18.5f,7,18.5f},0),"compact slime seat");
        m.effects().apply(Status_Effect::Strength,40,1);
        unsigned hits=0;
        for(int t=0;t<80;++t){
            Hostile_Context c;c.player_seen=true;c.player_alive=true;c.player_targetable=true;c.player_speed=500.f;
            c.player_position=m.get_position()+glm::vec3(.25f,0,0);m.alert(c.player_position);
            const auto result=m.update(.05f,w,c);
            hits+=result.player_damage>0;
            if(tier==0)ck(!result.player_damage&&!result.body_melee,"tiny contact harmless with strength and speed");
        }
        ck(tier==0?hits==0:hits>0,"size and seat actual combat");
        std::cout<<"tier "<<tier<<" seated="<<seated<<" damaging contacts="<<hits<<'\n';
    }
    for(unsigned tier=0;tier<3;++tier)for(bool loot:{false,true}){
        Mobs_Update owner;Dropped_Item_Manager drops;owner.set_hostiles_enabled(true);
        std::ostringstream out;out<<Wild_Mob_Save::magic<<'\n';Wild_Mob_Save::write(out,slime(tier,{22.5f,7,20.5f}));std::istringstream in(out.str());owner.load_wild(in);
        Mob_Player_View v;v.position={22.5f,7,23.5f};v.survival=false;v.overworld=false;v.natural_spawning=false;
        for(int i=0;i<10&&owner.hostile_positions().empty();++i)owner.update_tick(.05f,v,w,drops);
        ck(owner.hostile_positions().size()==1,"actual active size");
        const auto p=owner.hostile_positions().front();
        const auto eye=p+glm::vec3(0,hostile_stats(K::Slime,tier).height*.5f,2);
        ck(owner.aim(eye,{0,0,-1},4)>=0,"actual slime aim");
        Mob_Interact_Input attack;attack.left_click=true;attack.block_targets_entity=true;attack.survival=true;attack.player.position=eye;attack.player.mob_loot=loot;attack.projectile_damage=100;
        owner.interact(attack,drops);ck(owner.hostile_positions().empty(),"lethal credited strike");
        int xp=0,balls=0;for(const auto& d:drops.get_items()){xp+=d.experience;if(d.stack.type==B::Slimeball)balls+=d.stack.count;}
        ck(xp==(loot?int(1u<<tier):0),"size-specific XP");
        ck(tier==0&&loot?balls<=2:balls==0,"original slimeball rules");
    }
    std::cout<<"PASS five actual contact owners and six tier/reward paths.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);World_File f(root/"world.json");
    const bool tiny=mode.ends_with("tiny");
    if(mode.starts_with("verify")){
        World_Settings s;ck(f.load(s)&&s.player_vitals.has_value(),"saved player health");
        std::cout<<"actual tier "<<(tiny?0:1)<<" HP="<<s.player_vitals->health<<'\n';
        ck(tiny?s.player_vitals->health==20:(s.player_vitals->health<20&&s.player_vitals->health>0),"tiny harmless, medium damage");
        std::ifstream in(root/"wild_mobs_superflat.txt");Wild_Mob_Save::Store store;store.load(in);unsigned count=0;
        store.each([&](const auto&r){if(r.group==Wild_Mob_Save::Group::Hostile&&r.kind==unsigned(K::Slime)){++count;ck(r.tier==unsigned(!tiny),"size saved");}});
        ck(count==1,"live owner preserved");return 0;
    }
    ck(std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Slime contact";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=1;s.has_player_position=true;s.player_x=10.5f;s.player_y=7;s.player_z=13.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    Chunk_Block_Grid floor;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)floor.set(x,y,z,B::Stone);
    ck(f.save_chunk(0,0,0,key,floor)&&f.flush_chunks(key),"floor");
    {
        std::ofstream out(root/"wild_mobs_superflat.txt");out<<Wild_Mob_Save::magic<<'\n';Wild_Mob_Save::write(out,slime(tiny?0:1,{10.5f,7,13.0f}));ck(bool(out),"slime");
    }
    if(mode=="native"){
        Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
        for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16,7,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
        ck(w.is_chunk_loaded(0,0,0),"resident");native(w);
    }
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
