#include "mobs/Witch_Loot.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Motion_Death.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/chunks/Chunk.h"
#include "world/blocks/Magma_Block.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <thread>
namespace fs=std::filesystem;namespace W=Wild_Mob_Save;using B=Block_Types;using K=Hostile_Kind;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V player{16.5f,7,16.5f},at{10.5f,7,10.5f};
static W::Record record(K kind,V p,std::string name,bool recovered){
    W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(kind);r.tier=2;r.hp=1;r.position=p;r.custom_name=std::move(name);
    Mob_Equipment gear;
    if(recovered){Item_Stack helmet{B::Iron_Helmet,1,3};helmet.custom_name="Recovered helmet";ck(gear.equip_armor_from(helmet),"equip");}
    W::capture_equipment(r,gear);ck(W::valid(r),"valid hostile");return r;
}
static std::optional<W::Record> actor(Mobs_Update& m){std::ostringstream o;m.save_wild(o);std::istringstream i(o.str());W::Store s;s.load(i);std::optional<W::Record> r;s.each([&](const auto& x){if(x.group==W::Group::Hostile&&x.custom_name=="Environment victim")r=x;});return r;}
static int natural(const Dropped_Item_Manager& d,K kind,bool recovered){
    int generated=0,returned=0;
    for(const auto& i:d.get_items()){
        ck(!i.experience,"uncredited XP zero");
        if(i.stack.custom_name=="Recovered helmet"){ck(i.stack.type==B::Iron_Helmet&&i.stack.damage==3,"exact recovered properties");returned+=i.stack.count;continue;}
        if(kind==K::Zombie||kind==K::DuneWorn)ck(i.stack.type==B::Rotten_Flesh,"zombie ordinary flesh only");
        else if(kind==K::Skeleton||kind==K::RimeArcher)ck(i.stack.type==B::Bone||i.stack.type==B::Arrow,"skeleton ordinary bone/arrow only");
        else if(kind==K::Spider||kind==K::MineSpinner)ck(i.stack.type==B::Woven_Cord,"spider ordinary cord only");
        else if(kind==K::Witch)ck(std::ranges::find(Witch_Loot::ingredients,i.stack.type)!=Witch_Loot::ingredients.end(),"witch stock table only");
        else if(kind==K::Slime)ck(i.stack.type==B::Slimeball,"slime stock table only");
        generated+=i.stack.count;
    }
    ck(returned==int(recovered),"physical item exactly once");return generated;
}
static void native(Chunk_Manager& w){
    Hostile_Mob h(K::Zombie,"reject",at,2,false);Motion_Death ticket;ticket.begin(true);ticket.damage(h,1000);
    ck(ticket.pending()&&!h.is_dying(),"worker defers lethal state");auto no=[](){return false;};
    ck(!h.take_drowning_damage(ticket.take(),Death_Admission::from(no))&&!h.is_dying()&&!ticket.pending(),"failed reservation does not kill");
    unsigned cases=0;
    for(auto kind:{K::Zombie,K::Skeleton,K::Spider,K::DuneWorn,K::RimeArcher,K::MineSpinner,K::Witch})for(int condition=0;condition<3;++condition){
        bool enabled=condition!=2,recovered=condition!=0&&(kind==K::Zombie||kind==K::Skeleton);int pieces=0;
        for(int trial=0;trial<12;++trial){
            auto r=record(kind,at,"Environment victim",recovered);std::stringstream in;in<<W::magic<<'\n';W::write(in,r);
            Mobs_Update m;m.set_hostiles_enabled(true);m.load_wild(in);Dropped_Item_Manager d;Mob_Player_View v;
            v.position=player;v.alive=false;v.overworld=false;v.natural_spawning=false;v.survival=true;v.night=true;v.sky_brightness=0;v.mob_loot=enabled;
            for(int n=0;n<4;++n)m.update_tick(.05f,v,w,d);
            auto a=actor(m);ck(bool(a),"resident contact victim");auto foot=glm::ivec3(glm::floor(a->position))-glm::ivec3(0,1,0);
            ck(w.set_block_world(foot.x,foot.y,foot.z,Magma_Block::block),"magma");m.damage_environment(a->position,w,d,false,enabled);
            ck(!actor(m),"contact lethal");int first=natural(d,kind,recovered);m.damage_environment(a->position,w,d,false,enabled);
            ck(natural(d,kind,recovered)==first,"no duplicate contact rewards");pieces+=first;w.set_block_world(foot.x,foot.y,foot.z,B::Stone);++cases;
        }
        ck(enabled?pieces>0:pieces==0,"natural contact rule");std::cout<<"contact "<<unsigned(kind)<<" condition "<<condition<<" pieces "<<pieces<<'\n';
    }
    for(auto kind:{K::Zombie,K::Skeleton,K::Spider})for(int condition=0;condition<3;++condition){
        bool enabled=condition!=2,recovered=condition!=0&&(kind==K::Zombie||kind==K::Skeleton);int pieces=0;
        for(int trial=0;trial<12;++trial){
            auto r=record(kind,{10.5f,20,10.5f},"Environment victim",recovered);std::stringstream in;in<<W::magic<<'\n';W::write(in,r);Mobs_Update m;m.set_hostiles_enabled(true);m.load_wild(in);Dropped_Item_Manager d;Mob_Player_View v;
            v.position=player;v.alive=false;v.overworld=false;v.natural_spawning=false;v.survival=true;v.night=true;v.sky_brightness=0;v.mob_loot=enabled;
            for(int n=0;n<120;++n)m.update_tick(.05f,v,w,d);
            ck(!actor(m),"fall lethal");pieces+=natural(d,kind,recovered);++cases;
        }
        ck(enabled?pieces>0:pieces==0,"natural fall rule");std::cout<<"fall "<<unsigned(kind)<<" condition "<<condition<<" pieces "<<pieces<<'\n';
    }
    for(unsigned tier:{0u,1u,2u}){
        int pieces=0;
        for(int trial=0;trial<12;++trial){
            auto r=record(K::Slime,at,"Environment victim",false);r.tier=tier;std::stringstream in;in<<W::magic<<'\n';W::write(in,r);Mobs_Update m;m.set_hostiles_enabled(true);m.load_wild(in);Dropped_Item_Manager d;Mob_Player_View v;
            v.position=player;v.alive=false;v.overworld=false;v.natural_spawning=false;v.survival=true;v.night=true;v.sky_brightness=0;v.mob_loot=true;
            for(int n=0;n<4;++n)m.update_tick(.05f,v,w,d);
            auto a=actor(m);ck(bool(a),"slime resident");auto foot=glm::ivec3(glm::floor(a->position));
            // Direct fire avoids depending on the current jump height.
            ck(w.set_block_world(foot.x,foot.y,foot.z,B::Fire),"slime fire");m.damage_environment(a->position,w,d,false,true);
            ck(!actor(m),"slime lethal");pieces+=natural(d,K::Slime,false);w.set_block_world(foot.x,foot.y,foot.z,B::Air);++cases;
        }
        ck(tier==0?pieces>0:pieces==0,"only smallest slime drops balls");std::cout<<"slime tier "<<tier<<" pieces "<<pieces<<'\n';
    }
    for(auto kind:{K::Zombie,K::Skeleton}){
        int pieces=0;
        for(int trial=0;trial<12;++trial){
            auto r=record(kind,at,"Environment victim",false);std::stringstream in;in<<W::magic<<'\n';W::write(in,r);Mobs_Update m;m.set_hostiles_enabled(true);m.load_wild(in);Dropped_Item_Manager d;Mob_Player_View v;
            v.position=player;v.alive=false;v.overworld=true;v.natural_spawning=false;v.survival=true;v.night=false;v.sky_brightness=1;v.mob_loot=true;
            auto* chunk=w.get_chunk(0,0,0);ck(chunk,"sun resident chunk");
            for(int n=0;n<60;++n){
                for(int z=5;z<16;++z)for(int x=5;x<16;++x)for(int y=7;y<=10;++y)chunk->set_sky_light(x,y,z,15);
                m.update_tick(.05f,v,w,d);if(n>5&&!actor(m))break;
            }
            ck(!actor(m),"sunlight lethal");pieces+=natural(d,kind,false);++cases;
        }
        ck(pieces>0,"sunlight ordinary drops");std::cout<<"sun "<<unsigned(kind)<<" pieces "<<pieces<<'\n';
    }
    int drowned=0;for(int trial=0;trial<12;++trial){
        auto r=record(K::Zombie,{20.5f,7,16.5f},"Environment victim",false);std::stringstream in;in<<W::magic<<'\n';W::write(in,r);Mobs_Update m;m.set_hostiles_enabled(true);m.load_wild(in);Dropped_Item_Manager d;Mob_Player_View v;
        v.position=player;v.alive=false;v.overworld=false;v.natural_spawning=false;v.survival=true;v.night=true;v.sky_brightness=0;v.mob_loot=true;
        for(int n=0;n<850;++n){m.update_tick(.05f,v,w,d);if(n>5&&!actor(m))break;}
        ck(!actor(m),"drowning lethal");drowned+=natural(d,K::Zombie,false);++cases;
    }
    ck(drowned>0,"drowning natural flesh");
    std::cout<<"PASS "<<cases<<" lethal contact/fall/sun/drowning cases, no XP, no duplicates, exact gear ownership, denied admission.\n";
}
static std::string name(int n){return "Fall hostile "+std::to_string(n);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string mode=argv[1];fs::path root=argv[2];World_File f(root/"world.json");auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    if(mode=="verify"){
        std::ifstream wi(root/"wild_mobs_superflat.txt"),di(root/"dropped_items_superflat.txt");ck(bool(wi)&&bool(di),"saved owners");W::Store st;st.load(wi);unsigned alive=0;st.each([&](auto& r){if(r.custom_name.starts_with("Fall hostile"))++alive;});ck(!alive,"all named deaths");
        Dropped_Item_Manager d;ck(d.load(di),"saved drops");int flesh=0,bones=0,gear=0;for(auto& i:d.get_items()){ck(!i.experience,"environment XP zero");if(i.stack.type==B::Rotten_Flesh)flesh+=i.stack.count;else if(i.stack.type==B::Bone||i.stack.type==B::Arrow)bones+=i.stack.count;else if(i.stack.custom_name=="Recovered helmet")gear+=i.stack.count;}
        ck(flesh&&bones&&gear==1,"actual uncredited drops and owned helmet");std::cout<<"PASS actual flesh "<<flesh<<" bones/arrows "<<bones<<" helmet "<<gear<<" XP 0\n";return 0;
    }
    ck((mode=="native"||mode=="seed")&&fs::create_directories(root),"fresh");World_Settings s;s.name="Hostile environmental loot";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=1;s.day_time=.75f;s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Daylight,false);ck(f.save(s),"world");
    Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)g.set(x,6,z,B::Stone);
    if(mode=="native")for(int x=19;x<=21;++x)for(int z=15;z<=17;++z){for(int y=7;y<=9;++y)g.set(x,y,z,(x==20&&z==16)?B::Water:B::Stone);g.set(x,10,z,B::Stone);}
    ck(f.save_chunk(0,0,0,key,g)&&f.flush_chunks(key),"grid");
    if(mode=="seed"){std::ofstream out(root/"wild_mobs_superflat.txt");out<<W::magic<<'\n';for(int n=0;n<16;++n)W::write(out,record(n<8?K::Zombie:K::Skeleton,{4.5f+3.f*(n%8),20.f,n<8?5.5f:26.5f},name(n),n==0));ck(bool(out),"seed");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");native(w);
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
