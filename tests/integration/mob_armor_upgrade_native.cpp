#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/hostile/Zombie_Weapon.h"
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
using B=Block_Types;namespace W=Wild_Mob_Save;namespace Z=Zombie_Weapon;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Item_Stack diamond(){Item_Stack a{B::Diamond_Helmet,1};a.custom_name="Recovered diamond";a.damage=7;a.enchant_protection=2;return a;}
static Item_Stack leather(){Item_Stack a{B::Leather_Helmet,1};a.custom_name="Recovered leather";a.damage=3;a.leather_color=0x01dc2727u;return a;}
static bool exact_old(const Item_Stack& a){return a.type==B::Leather_Helmet&&a.count==1&&a.custom_name=="Recovered leather"&&a.damage==3&&a.leather_color==0x01dc2727u;}
static bool exact(const Item_Stack& a){return a.type==B::Diamond_Helmet&&a.count==1&&a.custom_name=="Recovered diamond"&&a.damage==7&&a.enchant_protection==2;}
static W::Record actor(float x,const char* name,bool occupied){
    W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.hp=20;r.position={x,7,8.5f};r.custom_name=name;
    if(occupied){Mob_Equipment gear;gear.set(Mob_Equipment_Slot::Chestplate,{B::Iron_Chestplate,1});W::capture_equipment(r,gear);}return r;
}
static auto ownership(Mobs_Update& m){
    std::stringstream ss;m.save_wild(ss);W::Store store;store.load(ss);
    unsigned caught=0,occupied=0;
    store.each([&](const auto&r){
        if(r.custom_name!="Picked"&&r.custom_name!="Occupied")return;
        Mob_Equipment e;ck(W::restore_equipment(r,e),"decode real gear");
        if(r.custom_name=="Picked"){if(exact(e.get(Mob_Equipment_Slot::Helmet))&&(e.recoverable_armor&1u))++caught;}
        else if(e.get(Mob_Equipment_Slot::Chestplate).type==B::Iron_Chestplate&&!e.recoverable_armor)++occupied;
    });
    return std::pair(caught,occupied);
}
static unsigned remaining(const Dropped_Item_Manager& drops,const char* name){
    unsigned n=0;for(const auto& d:drops.get_items())if(!d.shattered&&d.stack.custom_name==name)n+=d.stack.count;return n;
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    ck(World_Transaction::item_codec_detail::valid(diamond())&&World_Transaction::item_codec_detail::valid(leather()),"valid persistent fixture items");
    {Mob_Equipment e;auto old=leather();ck(e.equip_armor_from(old)&&old.is_empty(),"initial recovered armor");
        auto incoming=diamond();ck(e.can_upgrade_armor(incoming)&&e.upgrade_armor_from(incoming)&&exact_old(incoming),"exact exchange");
        ck(exact(e.get(Mob_Equipment_Slot::Helmet))&&(e.recoverable_armor&1u),"stronger equipped");
        auto weaker=leather();ck(!e.can_upgrade_armor(weaker)&&!e.upgrade_armor_from(weaker)&&exact_old(weaker),"no downgrade");
        auto equal=diamond();ck(!e.upgrade_armor_from(equal)&&exact(equal),"no equal swap");
        auto fresher=diamond();fresher.damage=1;ck(e.upgrade_armor_from(fresher)&&exact(fresher)&&e.get(Mob_Equipment_Slot::Helmet).damage==1,"durability tie-break");
    }
    for(bool release:{false,true}){Mob_Equipment natural;natural.set(Mob_Equipment_Slot::Helmet,{B::Iron_Helmet,1});auto offer=diamond();
        ck(natural.upgrade_armor_from(offer,release)&&(natural.recoverable_armor&1u),"natural armor replacement");
        ck(release?offer.type==B::Iron_Helmet:offer.is_empty(),"natural release policy");
    }
    const auto path=std::filesystem::path(argv[1]);ck(std::filesystem::create_directory(path),"fresh fixture");
    World_File f(path/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    for(int x:{5,10}){for(auto d:std::array<glm::ivec2,4>{{{1,0},{-1,0},{0,1},{0,-1}}})for(int y=7;y<=9;++y)c.set(x+d.x,y,8+d.y,B::Stone);c.set(x,10,8,B::Stone);}
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"pens");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    for(int n=0;n<1500&&!w.is_chunk_loaded(0,0,0);++n){w.update_player_position(8,7,17);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    std::stringstream input;input<<W::magic<<'\n';auto first=actor(5.5f,"Picked",false);Mob_Equipment old_gear;auto old=leather();ck(old_gear.equip_armor_from(old),"seed recovered leather helmet");W::capture_equipment(first,old_gear);W::write(input,first);W::write(input,actor(10.5f,"Occupied",true));
    Mobs_Update m;m.set_hostiles_enabled(true);m.load_wild(input);Dropped_Item_Manager drops;
    drops.spawn(diamond(),{5.5f,7.03f,8.5f},{0,0,0},0.f);
    Item_Stack offer{B::Gold_Chestplate,1};offer.custom_name="Occupied offer";drops.spawn(offer,{10.5f,7.03f,8.5f},{0,0,0},0.f);
    Mob_Player_View p;p.position={8.5f,7,17.5f};p.alive=false;p.overworld=false;p.night=true;p.sky_brightness=0;p.natural_spawning=false;p.mob_griefing=false;
    for(int n=0;n<20;++n)m.update_tick(.05f,p,w,drops);
    ck(ownership(m)==std::pair(0u,1u)&&remaining(drops,"Recovered diamond")==1&&remaining(drops,"Recovered leather")==0,"mobGriefing protects item");
    p.mob_griefing=true;
    for(int n=0;n<40;++n)m.update_tick(.05f,p,w,drops);
    ck(ownership(m)==std::pair(1u,1u)&&remaining(drops,"Recovered diamond")==0&&remaining(drops,"Occupied offer")==1&&remaining(drops,"Recovered leather")==1,"actual in-place armor exchange once");
    std::stringstream saved;m.save_wild(saved);m.shutdown();
    // Use the exact serialized equipment, but place the test actors in the
    // center of their pens again. Random wandering against a pen wall can
    // leave a sleeping actor whose saved AABB touches a wall after rounding.
    W::Store saved_store;saved_store.load(saved);std::stringstream center;center<<W::magic<<'\n';
    saved_store.each([&](auto r){if(r.custom_name=="Picked")r.position={5.5f,7,8.5f};else if(r.custom_name=="Occupied")r.position={10.5f,7,8.5f};W::write(center,r);});
    Mobs_Update restored;restored.set_hostiles_enabled(true);restored.load_wild(center);
    for(int n=0;n<30;++n)restored.update_tick(.05f,p,w,drops);
    ck(ownership(restored)==std::pair(1u,1u),"actual world wake metadata");
    const auto positions=restored.hostile_positions();auto pos=std::find_if(positions.begin(),positions.end(),[](glm::vec3 v){return glm::distance(v,glm::vec3(5.5f,7,8.5f))<3.f;});
    ck(pos!=positions.end(),"reloaded first actor resident");
    ck(restored.damage_hostile_near(*pos,1.f,100.f,drops),"actual lethal environmental/guardian path");
    ck(remaining(drops,"Recovered diamond")==1,"recover exactly one helmet");
    for(int n=0;n<10;++n)restored.update_tick(.05f,p,w,drops);
    ck(remaining(drops,"Recovered diamond")==1,"no double reward");
    bool recovered=false;for(const auto& d:drops.get_items())if(!d.shattered&&exact(d.stack))recovered=true;
    ck(recovered,"returned exact armor damage, name, enchantment");
    bool old_exact=false;for(const auto& d:drops.get_items())if(!d.shattered&&exact_old(d.stack))old_exact=true;
    ck(old_exact&&remaining(drops,"Recovered leather")==1,"old recovered armor remains exact and unique");
    std::cout<<"PASS better armor exchange, metadata return, both recovered owners survive save/wake and death exactly once.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
