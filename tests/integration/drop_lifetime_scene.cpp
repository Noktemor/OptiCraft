#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <thread>
using B=Block_Types;using V=glm::vec3;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Dropped_Item item(B t,V p,float age,int n=1,float delay=0.f){Dropped_Item i;i.stack={t,n};i.position=p;i.age=age;i.pickup_delay=delay;return i;}
static Dropped_Item xp(V p,float age){auto i=item(B::Experience_Orb,p,age);i.experience=5;return i;}
static void encode(std::ostream& o,std::span<const Dropped_Item> a){o<<"OC_DROPS 1 "<<a.size()<<'\n';for(auto& i:a)ck(Dropped_Item_Codec::write(o,i),"codec");}
static void native(Chunk_Manager& w){
    ck(Config::dropped_item_lifetime==300.f&&Config::dropped_projectile_lifetime==120.f,"separate lifetime limits");
    auto ordinary=item(B::Iron_Ingot,{8,7.02f,8},150,3);
    auto expired=item(B::Gold_Ingot,{16.5f,7.02f,19.5f},299.98f,2,0);
    auto orb=xp({24.5f,7.02f,8},150);
    auto anchor=item(B::Arrow,{12.25f,7.5f,8.5f},119.98f);
    anchor.button_anchor=Arrow_Button_Anchor{{12,7,8},static_cast<B>(302),5};
    auto virtual_arrow=anchor;virtual_arrow.thrown=true;virtual_arrow.recovery=Arrow_Recovery::No_Item;ck(virtual_arrow.lifetime()==120.f,"projectile lifetime");
    auto remote=item(B::Stone,{1024.5f,7.02f,8.5f},299.8f);
    const std::array rows{ordinary,expired,orb,anchor,remote};std::ostringstream out;encode(out,rows);std::istringstream in(out.str());Dropped_Item_Manager d;ck(d.load(in),"actual active records");
    Inventory bag;bag.set_mode(Game_Mode::Survival);
    d.update(.05f,w,{16.5f,7.f,19.5f},1.8f,&bag);
    bool ir=false,ex=false,far=false;
    ck(d.get_items().size()==3,"expired arrow and gold removed");
    for(auto& i:d.get_items()){
        if(i.stack.type==B::Iron_Ingot)ir=i.age>150;
        if(i.experience)ex=i.age>150&&i.experience==5;
        if(i.stack.type==B::Stone)far=i.age==remote.age;
    }
    ck(ir&&ex&&far,"old items, XP survive; remote does not age");
    for(size_t k=0;k<Inventory::k_panel_slot_count;++k)ck(bag.get_panel_slot(k).type!=B::Gold_Ingot,"expired item cannot be picked up");
    // Already-expired anchor on import must not linger in an unloaded bucket.
    anchor.age=120.f;ordinary.age=299.99f;std::array stored{anchor,ordinary,remote};std::ostringstream o;encode(o,stored);std::istringstream q(o.str());Dropped_Item_Manager parked;ck(parked.load_streaming(q)&&parked.size()==2,"expired anchored arrow discarded at import");
    std::cout<<"PASS age boundary, XP, no last-tick pickup, projectile and dormant controls\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");auto mode=std::string(argv[1]);auto root=fs::path(argv[2]);World_File f(root/"world.json");
    if(mode=="verify"){
        std::ifstream in(root/"dropped_items_superflat.txt");Dropped_Item_Manager d;ck(in&&d.load(in),"saved drops");int seen=0;
        for(const auto& i:d.get_items()){
            std::cout<<"type "<<unsigned(i.stack.type)<<" age "<<i.age<<" count "<<i.stack.count<<" xp "<<i.experience<<'\n';
            if(i.stack.type==B::Iron_Ingot)ck(i.stack.count==3&&i.age>150&&i.age<300,"old drop alive");
            else if(i.experience)ck(i.experience==5&&i.age>150&&i.age<300,"old XP alive");
            else if(i.stack.type==B::Stone)ck(i.age>=299.79f&&i.age<=299.81f,"dormant age frozen");
            else ck(false,"expired record leaked");++seen;
        }
        ck(seen==3,"three expected records");
        Inventory bag;bag.set_mode(Game_Mode::Survival);std::ifstream inv(root/"inventory.txt");if(inv)bag.deserialize(std::string(std::istreambuf_iterator<char>(inv),{}));for(size_t i=0;i<Inventory::k_panel_slot_count;++i)ck(bag.get_panel_slot(i).type!=B::Gold_Ingot,"no expired pickup");
        std::cout<<"PASS actual old resources/XP, new expiry and dormant owner\n";return 0;
    }
    ck((mode=="native"||mode=="seed")&&fs::create_directories(root),"fresh");
    World_Settings s;s.name="Five minute physical drops";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=19.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)g.set(x,y,z,B::Stone);g.set(12,7,8,static_cast<B>(302));g.set_meta(12,7,8,5);
    ck(f.save_chunk(0,0,0,key,g)&&f.flush_chunks(key),"floor");
    if(mode=="seed"){
        const std::array rows{item(B::Iron_Ingot,{8.5f,7.02f,8.5f},150,3),item(B::Gold_Ingot,{16.5f,7.02f,19.5f},299.9f,2,1.f),xp({24.5f,7.02f,8.5f},150),item(B::Stone,{1024.5f,7.02f,8.5f},299.8f)};
        std::ofstream out(root/"dropped_items_superflat.txt");encode(out,rows);ck(bool(out),"seed items");return 0;
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16,7,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");native(w);return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
