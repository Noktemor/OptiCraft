#include "world/storage/World_File.h"
#include "world/storage/Inventory_Codec.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/player/Inventory.h"
#include "entities/player/Player_Vitals.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Mobs_Update.h"
#include "entities/items/Dropped_Item.h"
#include "world/chunks/Chunk_Manager.h"
#include <thread>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char* why){if(!b)throw std::runtime_error(why);}
static constexpr glm::vec3 player{9.5f,705.f,14.5f};
static W::Record zombie(glm::vec3 p,const char* name){
    W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.hp=20;r.custom_name=name;r.position=p;return r;
}
static W::Record source(Mobs_Update& mobs){
    std::ostringstream out;mobs.save_wild(out);std::istringstream in(out.str());W::Store records;records.load(in);
    W::Record r;bool found=false;records.each([&](const auto& a){if(a.custom_name=="Recoil zombie"){r=a;found=true;}});ck(found,"source preserved");return r;
}
static void native(Chunk_Manager& w){
    Mobs_Update mobs;Dropped_Item_Manager drops;mobs.set_hostiles_enabled(true);
    std::ostringstream out;out<<W::magic<<'\n';W::write(out,zombie({9.5f,705,12.7f},"Recoil zombie"));W::write(out,zombie({20.5f,705,14.5f},"Decoy"));
    std::istringstream in(out.str());mobs.load_wild(in);
    Mob_Player_View v;v.position=player;v.natural_spawning=false;v.survival=true;v.overworld=false;v.night=true;
    uint64_t id=0;
    for(int tick=0;tick<100&&!id;++tick){auto result=mobs.update_tick(.05f,v,w,drops);for(auto h:result.player_hits)if(h.body_contact){id=h.body_contact;break;}}
    ck(id,"actual body attack");const auto before=source(mobs);ck(before.hp==20,"attacker full HP");
    ck(!mobs.shield_recoil(0,player)&&!mobs.shield_recoil(UINT64_MAX,player)&&!mobs.shield_recoil(id,{100,705,100}),"zero, stale and far identities ignored");
    ck(mobs.shield_recoil(id,player),"exact attacker displaced");
    for(int i=0;i<3;++i)mobs.update_tick(.05f,v,w,drops);
    const auto after=source(mobs);const auto d0=glm::distance(glm::vec2(before.position.x,before.position.z),glm::vec2(player.x,player.z));
    const auto d1=glm::distance(glm::vec2(after.position.x,after.position.z),glm::vec2(player.x,player.z));
    std::cout<<"distance "<<d0<<" -> "<<d1<<", HP "<<before.hp<<" -> "<<after.hp<<'\n';
    ck(d1>d0+.07f&&after.hp==before.hp&&drops.get_items().empty(),"real motion, no damage or reward");
    std::cout<<"PASS ordinary contact and recoil physics\n";
}
int main(int argc,char**argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1],hand=argv[2];const bool off=hand=="off",rear=hand=="rear";ck(hand=="main"||off||rear,"hand");
    const std::filesystem::path root=argv[3];World_File file(root/"world.json");World_Settings s;
    if(mode=="verify"){
        ck(file.load(s)&&s.player_vitals&&s.player_vitals->health==(rear?17:20),"shield health exact");
        std::ifstream input(root/"inventory.txt");ck(bool(input),"inventory");std::string bytes{std::istreambuf_iterator<char>(input),{}};
        Inventory inv;inv.set_mode(Game_Mode::Survival);inv.deserialize(bytes);
        auto item=off?inv.offhand():inv.get_selected_stack();
        ck(item.type==B::Banded_Shield&&item.count==1&&item.damage==(rear?0:4),"shield wear exact");
        std::ifstream mi(root/"wild_mobs.txt");W::Store store;store.load(mi);bool found=false;
        store.each([&](const auto& a){if(a.custom_name=="Recoil zombie"){ck(a.hp==20,"attacker unharmed");found=true;}});ck(found,"named actor saved");
        std::cout<<"PASS saved health "<<s.player_vitals->health<<" damage "<<item.damage<<" source unchanged "<<hand<<"\n";return 0;
    }
    ck((mode=="seed"||mode=="native")&&std::filesystem::create_directories(root),"fixture");
    s.name="Shield recoil";s.difficulty=1;s.day_time=.75f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Natural_Regeneration,false);s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;
    s.player_x=9.5f;s.player_y=705;s.player_z=14.5f;s.player_vitals=Player_Vitals::State{};s.player_vitals->food=16;s.player_vitals->saturation=0.f;
    ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    ck(file.save_chunk(0,22,0,g.get_storage_key(),b)&&file.flush_chunks(g.get_storage_key()),"arena");
    if(mode=="native"){
        auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);
        Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
        for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
        ck(w.is_chunk_loaded(0,22,0),"resident");native(w);return 0;
    }
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    *inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Banded_Shield,1};
    if(off)inv.swap_offhand();
    std::ofstream inv_out(root/"inventory.txt");inv_out<<inv.serialize();ck(bool(inv_out),"seed shield");
    auto guard=zombie({9.5f,705, rear?18.5f:10.5f},"Recoil zombie");
    std::ofstream mobs(root/"wild_mobs.txt");mobs<<W::magic<<'\n';W::write(mobs,guard);ck(bool(mobs),"seed zombie");
    std::cout<<"PASS seed zombie and "<<hand<<" shield.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
