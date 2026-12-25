#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Snow_Layers.h"
#include "physics/Shallow_Contact.h"
#include "physics/Bed_Collision.h"
#include "entities/player/Player.h"
#include "entities/items/Dropped_Item.h"
#include "entities/animals/Pig.h"
#include "entities/animals/Horse.h"
#include "entities/animals/Passive_Animal.h"
#include "entities/hostile/Hostile_Mob.h"
#include "mobs/Mobs_Update.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <thread>
#include <stdexcept>
#include <cmath>
using B=Block_Types;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void feet(float actual,float expected,const char* label){std::cout<<label<<" feet "<<actual<<'\n';ck(std::abs(actual-expected)<.035f,label);}
static void native(Chunk_Manager&w){
    const auto test=[](float h){
        return Shallow_Contact::surface(.5f,.5f,9,6,.25f,[&](int,int y,int)->std::optional<float>{return y==7?h:0.f;},[](float){return true;});
    };
    ck(!test(0)&&test(.5f)==7.5f&&test(.875f)==7.875f&&!test(1),"exact variable support");
    for(auto [x,h]:{std::pair<float,float>{12.5f,7.f},{20.5f,7.501f},{28.5f,7.876f}}){
        Player p;p.set_position({x,9,8.5f});p.set_fall_damage_enabled(true);
        Passive_Animal cow(Passive_Kind::Cow,"snow",{x,9,13.5f});
        for(int i=0;i<70;++i){p.update(.05f,w);cow.seek_towards(cow.get_position());cow.update(.05f,w);}
        ck(p.is_on_ground(),"player grounded");feet(p.get_position().y,h,"player");
        feet(cow.get_position().y,h,"cow");
    }
    {
        Pig p("snow",{20.5f,9,20.5f});Horse horse("snow",{20.5f,9,20.5f});
        Hostile_Mob z(Hostile_Kind::Zombie,"snow",{20.5f,9,20.5f},2,false);
        for(int i=0;i<70;++i){
            p.seek_towards(p.get_position());p.update(.05f,w);
            horse.seek_towards(horse.get_position());Horse_Context hc;hc.player_alive=false;horse.update(.05f,w,hc,{});
            Hostile_Context c;c.player_alive=false;z.update(.05f,w,c);
        }
        feet(p.get_position().y,7.501f,"pig");feet(horse.get_position().y,7.501f,"horse");feet(z.get_position().y,7.501f,"zombie");
        Dropped_Item_Manager drops;drops.spawn({B::Stone,1},{20.5f,9,20.5f},{});
        for(int i=0;i<80;++i)drops.update(.05f,w,{8,7,8},1.8f,nullptr);
        ck(drops.get_items().size()==1,"item");feet(drops.get_items()[0].position.y,7.5f,"item");
    }
    {
        Mobs_Update m;Dropped_Item_Manager drops;Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Passive;r.kind=unsigned(Passive_Kind::Cow);r.hp=10;r.position={20.5f,7.501f,8.5f};
        std::ostringstream out;out<<Wild_Mob_Save::magic<<'\n';Wild_Mob_Save::write(out,r);std::istringstream in(out.str());m.load_wild(in);
        Mob_Player_View p;p.position={20.5f,7.5f,12.5f};p.natural_spawning=false;p.survival=false;p.overworld=false;
        for(int i=0;i<10&&m.debug_counts().passive==0;++i)m.update_tick(.05f,p,w,drops);
        ck(m.debug_counts().passive==1,"saved snow-support cow wakes");
    }
    std::cout<<"PASS variable snow depth, three player/cow contacts, pig/horse/zombie/item, actual saved owner.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];World_File f(root/"world.json");
    if(mode=="verify"){
        World_Settings s;ck(f.load(s)&&s.has_player_position,"player save");feet(s.player_y,7.501f,"actual player");
        std::ifstream in(root/"wild_mobs_superflat.txt");Wild_Mob_Save::Store store;store.load(in);unsigned count=0;
        store.each([&](const auto&r){if(r.custom_name=="Dust"||r.custom_name=="Half"||r.custom_name=="Thick"){++count;ck(r.hp>0&&std::isfinite(r.position.y),"live saved cow");std::cout<<r.custom_name<<" saved feet "<<r.position.y<<'\n';}});
        ck(count==3,"three saved cows");std::cout<<"PASS actual player contact and three live named cows persisted.\n";return 0;
    }
    ck(std::filesystem::create_directories(root),"fresh");
    World_Settings s;s.name="Snow support";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=20.5f;s.player_y=9.f;s.player_z=8.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);if(x>=8){grid.set(x,7,z,Snow_Layers::block);grid.set_meta(x,7,z,x<16?0:x<24?3:6);}}
    ck(f.save_chunk(0,0,0,key,grid)&&f.flush_chunks(key),"floor");
    {
        std::ofstream out(root/"wild_mobs_superflat.txt");out<<Wild_Mob_Save::magic<<'\n';
        for(auto [x,name]:{std::pair<float,const char*>{12.5f,"Dust"},{20.5f,"Half"},{28.5f,"Thick"}}){Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Passive;r.kind=unsigned(Passive_Kind::Cow);r.position={x,8,13.5f};r.hp=10;r.custom_name=name;Wild_Mob_Save::write(out,r);}
        ck(bool(out),"cows");
    }
    if(mode=="native"){
        Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
        for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16,7,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
        ck(w.is_chunk_loaded(0,0,0),"resident");native(w);
    }
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
