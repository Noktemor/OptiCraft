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
static Item_Stack diamond(){Item_Stack a{B(100),1};a.custom_name="Recoverable diamond";a.damage=13;a.enchant_sharpness=2;return a;}
static bool exact(const Item_Stack& a){return a.type==B(100)&&a.count==1&&a.custom_name=="Recoverable diamond"&&a.damage==13&&a.enchant_sharpness==2;}
static W::Record actor(float x,const char* name,bool occupied){
    W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.hp=20;r.position={x,7,8.5f};r.custom_name=name;
    if(occupied){Mob_Equipment gear;gear.set(Mob_Equipment_Slot::MainHand,{Z::iron_sword,1});W::capture_equipment(r,gear);}return r;
}
static auto ownership(Mobs_Update& m){
    std::stringstream ss;m.save_wild(ss);W::Store store;store.load(ss);
    unsigned caught=0,occupied=0;
    store.each([&](const auto&r){
        if(r.custom_name!="Picked"&&r.custom_name!="Occupied")return;
        Mob_Equipment e;ck(W::restore_equipment(r,e),"decode real gear");
        const auto& hand=e.get(Mob_Equipment_Slot::MainHand);
        if(r.custom_name=="Picked"){if(exact(hand)&&e.recoverable_weapon)++caught;}
        else if(hand.type==Z::iron_sword&&!e.recoverable_weapon)++occupied;
    });
    return std::pair(caught,occupied);
}
static unsigned remaining(const Dropped_Item_Manager& drops,const char* name){
    unsigned n=0;for(const auto& d:drops.get_items())if(!d.shattered&&d.stack.custom_name==name)n+=d.stack.count;return n;
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    // Exact encoded hand extension, including old armor-only record readability.
    Mob_Equipment gear;auto item=diamond();ck(gear.equip_weapon_from(item)&&item.is_empty(),"physical transfer");
    auto other=diamond();ck(!gear.equip_weapon_from(other)&&exact(other),"occupied rejection");
    auto row=actor(5.5f,"Codec",false);W::capture_equipment(row,gear);
    ck((row.recoverable_armor&W::weapon_recovery_bit)!=0&&!row.equipment_extra.empty(),"tagged payload");
    for(int ver:{10,14,20}){
        std::stringstream ss;W::write(ss,row,ver);W::Record r;ck(W::read(ss,r,ver),"row read");
        Mob_Equipment loaded;ck(W::restore_equipment(r,loaded)&&loaded.recoverable_weapon&&exact(loaded.get(Mob_Equipment_Slot::MainHand)),"exact metadata");
    }
    auto bad=row;bad.equipment_extra.clear();ck(!W::valid(bad),"missing hand payload rejected");
    bad=row;bad.kind=unsigned(Hostile_Kind::Skeleton);ck(!W::valid(bad),"wrong holder rejected");
    auto legacy=actor(5.5f,"Plain",true);Mob_Equipment plain;ck(W::restore_equipment(legacy,plain)&&!plain.recoverable_weapon&&plain.get(Mob_Equipment_Slot::MainHand).type==Z::iron_sword,"old simple main-hand row");
    const auto path=std::filesystem::path(argv[1]);ck(std::filesystem::create_directory(path),"fresh fixture");
    World_File f(path/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    for(int x:{5,10}){for(auto d:std::array<glm::ivec2,4>{{{1,0},{-1,0},{0,1},{0,-1}}})for(int y=7;y<=9;++y)c.set(x+d.x,y,8+d.y,B::Stone);c.set(x,10,8,B::Stone);}
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"pens");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    for(int n=0;n<1500&&!w.is_chunk_loaded(0,0,0);++n){w.update_player_position(8,7,17);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    std::stringstream input;input<<W::magic<<'\n';W::write(input,actor(5.5f,"Picked",false));W::write(input,actor(10.5f,"Occupied",true));
    Mobs_Update m;m.set_hostiles_enabled(true);m.load_wild(input);Dropped_Item_Manager drops;
    drops.spawn(diamond(),{5.5f,7.03f,8.5f},{0,0,0},0.f);
    Item_Stack offer{B(1330),1};offer.custom_name="Occupied offer";drops.spawn(offer,{10.5f,7.03f,8.5f},{0,0,0},0.f);
    Mob_Player_View p;p.position={8.5f,7,17.5f};p.alive=false;p.overworld=false;p.night=true;p.sky_brightness=0;p.natural_spawning=false;p.mob_griefing=false;
    for(int n=0;n<20;++n)m.update_tick(.05f,p,w,drops);
    ck(ownership(m)==std::pair(0u,1u)&&remaining(drops,"Recoverable diamond")==1,"mobGriefing protects item");
    p.mob_griefing=true;
    for(int n=0;n<40;++n)m.update_tick(.05f,p,w,drops);
    ck(ownership(m)==std::pair(1u,1u)&&remaining(drops,"Recoverable diamond")==0&&remaining(drops,"Occupied offer")==1,"actual spatial pickup once");
    std::stringstream saved;m.save_wild(saved);m.shutdown();
    Mobs_Update restored;restored.set_hostiles_enabled(true);restored.load_wild(saved);
    for(int n=0;n<30;++n)restored.update_tick(.05f,p,w,drops);
    ck(ownership(restored)==std::pair(1u,1u),"actual world wake metadata");
    ck(restored.damage_hostile_near({5.5f,7,8.5f},2.f,100.f,drops),"actual lethal environmental/guardian path");
    ck(remaining(drops,"Recoverable diamond")==1,"recover exactly one weapon");
    for(int n=0;n<10;++n)restored.update_tick(.05f,p,w,drops);
    ck(remaining(drops,"Recoverable diamond")==1,"no double reward");
    bool recovered=false;for(const auto& d:drops.get_items())if(!d.shattered&&exact(d.stack))recovered=true;
    ck(recovered,"returned exact damage, name, enchantment");
    std::cout<<"PASS all old-row variants, rich weapon codec, rule/pickup/occupied-slot/wake and exact one-time environmental recovery.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
