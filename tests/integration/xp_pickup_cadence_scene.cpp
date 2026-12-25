#include "entities/items/Dropped_Item.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using V=glm::vec3;namespace fs=std::filesystem;
static constexpr V player{16.5f,7.f,16.5f};
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Dropped_Item orb(int xp){Dropped_Item i;i.stack={B::Experience_Orb,1};i.experience=xp;i.position=player+V(0,.6f,0);return i;}
static size_t remaining(const Dropped_Item_Manager& d){size_t count=0;for(auto& i:d.get_items())if(i.experience>0&&!i.collecting)++count;return count;}
static int stones(const Inventory& inv){int n=0;for(size_t k=0;k<Inventory::k_panel_slot_count;++k){const auto& s=inv.get_panel_slot(k);if(s.type==B::Stone)n+=s.count;}return n;}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    std::string mode=argv[1];fs::path root=argv[2];World_File f(root/"world.json");
    Inventory bag;bag.set_mode(Game_Mode::Survival);
    if(mode=="verify"){
        std::ifstream io(root/"inventory.txt");ck(bool(io),"saved bag");bag.deserialize(std::string(std::istreambuf_iterator<char>(io),{}));
        std::ifstream in(root/"dropped_items_superflat.txt");Dropped_Item_Manager d;ck(in&&d.load(in),"saved drops");
        ck(bag.total_xp()==21&&remaining(d)==0&&stones(bag)==7,"exact XP and ordinary items");
        std::cout<<"PASS all 6 XP orbs/21 XP collected once, normal pickup unaffected\n";return 0;
    }
    ck((mode=="native"||mode=="seed")&&fs::create_directories(root),"fresh");
    World_Settings s;s.name="Orb pickup cadence";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)g.set(x,y,z,B::Stone);
    ck(f.save_chunk(0,0,0,key,g)&&f.flush_chunks(key),"floor");
    Dropped_Item normal;normal.stack={B::Stone,7};normal.position=player;
    std::ostringstream seed;seed<<"OC_DROPS 1 7\n";for(int xp=1;xp<=6;++xp)ck(Dropped_Item_Codec::write(seed,orb(xp)),"orb");ck(Dropped_Item_Codec::write(seed,normal),"ordinary");
    if(mode=="seed"){std::ofstream out(root/"dropped_items_superflat.txt");out<<seed.str();std::ofstream inv(root/"inventory.txt");inv<<bag.serialize();ck(bool(out)&&bool(inv),"seed");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int n=0;n<2000&&!w.is_chunk_loaded(0,0,0);++n){w.update_player_position(16,7,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    Dropped_Item_Manager drops;std::istringstream input(seed.str());ck(drops.load(input),"load scene");
    for(int tick=1;tick<=12;++tick){
        drops.update(.05f,w,player,1.8f,&bag);
        int collected=(tick+1)/2;
        ck(bag.total_xp()==collected*(collected+1)/2&&remaining(drops)==size_t(6-collected),"exact 2 tick orb cadence");
        ck(stones(bag)==7,"ordinary pickup not throttled");
        std::cout<<"tick "<<tick<<" xp "<<bag.total_xp()<<" remaining "<<remaining(drops)<<"\n";
    }
    std::ostringstream saved;drops.save(saved);std::istringstream reload(saved.str());Dropped_Item_Manager reopened;ck(reopened.load(reload)&&remaining(reopened)==0,"no collected XP persisted");
    std::cout<<"PASS six orbs in 11 ticks; ordinary item picked on first tick; no duplicate on reload\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
