#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Container_Session.h"
#include "world/structures/Beacon_Logic.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "core/game/Hud_Item_Slot.h"
#include "utils/text/Localization.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
namespace fs=std::filesystem;using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"fresh fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    ck(Localization::get().set_language("ru")&&make_hud_slot({B(1341),1}).name=="Алмазный блок"&&make_hud_slot({B(1342),1}).name=="Лазуритовый блок","localization");
    const std::array<B,6> compact{B(257),B(258),B(259),B(1338),B(1341),B(1342)},items{B::Iron_Ingot,B::Gold_Ingot,B::Copper_Ingot,B::Emerald,B::Diamond,B::Lapis_Lazuli};
    for(size_t i=0;i<compact.size();++i){
        auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
        for(auto& slot:table.slots)slot={items[i],1};
        Inventory inventory;inventory.set_mode(Game_Mode::Survival);Container_Session session;session.open(table);
        ck(session.peek_crafting_output().type==compact[i]&&session.peek_crafting_output().count==1,"actual bench recipe");
        session.click_slot(session.get_output_slot_index(),inventory);
        ck(session.get_carried().type==compact[i]&&session.get_carried().count==1,"bench takes one block");
        for(const auto& slot:table.slots)ck(slot.is_empty(),"all nine debited");
        ck(session.close(inventory),"return block to bag");
        ck(inventory.prepare_craft_grid({compact[i],B::Air,B::Air,B::Air}),"from actual bag into hand crafting");
        ck(inventory.peek_craft_output().type==items[i]&&inventory.peek_craft_output().count==9,"reverse result");
        inventory.click_craft_output();
        ck(inventory.get_craft_slot(0).is_empty()&&inventory.get_carried_stack().count==9&&inventory.get_carried_stack().type==items[i],"exact nine back");
    }
    ck(!Beacon_Logic::mineral(B(1342))&&Beacon_Logic::mineral(B(1341))&&Beacon_Logic::mineral(B(1338)),"beacon material rules");
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(1);
    auto ch=w.get_chunk_coords_for_world(8,240,8);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(ch.x,ch.y,ch.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(ch.x,ch.y,ch.z),"resident beacon fixture");
    for(int z=-1;z<=1;++z)for(int x=-1;x<=1;++x)ck(w.set_block_world(8+x,239,8+z,compact[size_t((z+1)*3+x+1)%5]),"mixed pyramid");
    ck(w.place_player_block_world({8,240,8},Beacon_Logic::block),"player beacon placement");
    ck(w.get_block_meta_world(8,240,8)==Beacon_Logic::unconfigured,"new player beacon is unpaid");
    std::vector<Chunk_Manager::Beacon_Pulse> pulses;
    w.nearby_expedition_beacons({8.5f,241,8.5f},pulses);
    ck(pulses.size()==1&&pulses.front().focus==Beacon_Logic::no_power,"visible unpaid beam without power");
    ck(!w.set_block_world(8,240,8,Beacon_Logic::block)&&w.get_block_meta_world(8,240,8)==Beacon_Logic::unconfigured,"repeated setblock cannot activate");
    ck(w.set_block_meta_world(8,240,8,3),"confirm Haste");
    ck(!w.set_block_world(8,240,8,Beacon_Logic::block)&&w.get_block_meta_world(8,240,8)==3,"repeated setblock preserves paid power");
    w.nearby_expedition_beacons({8.5f,241,8.5f},pulses);
    ck(pulses.size()==1&&pulses.front().focus==3,"paid beam grants only Haste");
    ck(w.expedition_beacon_level({8,240,8})==1,"real manager accepts diamond and emerald mixed pyramid");
    ck(w.set_block_world(9,239,8,B(1342))&&w.expedition_beacon_level({8,240,8})==0,"lapis does not power real beacon");
    ck(w.set_block_world(9,239,8,B(1341))&&w.expedition_beacon_level({8,240,8})==1,"diamond restores beacon");
    std::cout<<"PASS six complete resource cycles, 54 resources returned exactly, real mixed beacon rejects lapis.\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
