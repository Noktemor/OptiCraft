#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/crafting/Leather_Dye.h"
#include "world/crafting/Leather_Wash.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
static Item_Stack actual(unsigned i){Item_Stack s{i?B::Leather_Boots:B::Leather_Helmet,1,3};s.custom_name=i?"Blue Boots":"Red Helm";s.enchant_protection=1;s.anvil_work=1;return s;}
static Item_Stack expected(unsigned i){auto s=actual(i);s.leather_color=Leather_Dye::pack(Leather_Dye::palette[i?11:14]);return s;}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    const bool verify=argc==3&&std::string_view(argv[1])=="verify";
    const auto path=std::filesystem::path(argv[verify?2:1]);if(!verify)ck(!std::filesystem::exists(path)&&std::filesystem::create_directories(path),"fresh world");
    World_Settings s;s.name="Leather wash";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";
    s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=12.5f;
    World_File file(path/"world.json");if(!verify)ck(file.save(s),"world");else ck(file.load(s),"saved world");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(file,g->get_storage_key());w.set_vertical_radius(1);
    auto deadline=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<deadline){w.update_player_position(8.5f,7,12.5f);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(verify){
        ck(w.get_block_meta_world(8,7,10)==2&&w.get_block_meta_world(12,7,10)==0&&w.get_block_meta_world(16,7,10)==4,"one water level, empty/lava unchanged");
        std::ifstream in(path/"inventory.txt");ck(bool(in),"saved inventory");
        std::string text((std::istreambuf_iterator<char>(in)),{});Inventory inv;inv.set_mode(Game_Mode::Survival);inv.deserialize(text);
        auto wet=expected(0);wet.leather_color=0;auto dry=expected(1);
        ck(Item_Stack_Transfer::same(inv.get_hotbar_slot(0),wet)&&inv.get_hotbar_slot(0).count==1,"washed armor exact fields");
        ck(Item_Stack_Transfer::same(inv.get_hotbar_slot(1),dry)&&inv.get_hotbar_slot(1).count==1,"dry/lava armor unchanged");
        std::cout<<"PASS real cauldron wash and rejected empty/lava use persisted.\n";return 0;
    }
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)if(w.get_block_world(x,6,z)!=B::Stone)
        ck(w.set_block_world(x,6,z,B::Stone),"floor");
    const uint8_t levels[]={3,0,4};
    for(unsigned i=0;i<3;++i)ck(w.set_block_world(8+int(i)*4,7,10,Cauldron_Logic::block,levels[i]),"real cauldron");
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    *inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)=expected(0);
    *inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start+1)=expected(1);
    std::ofstream seed(path/"inventory.txt");seed<<inv.serialize();ck(bool(seed),"colored inventory");seed.close();
    ck(w.save_all(),"save fixture");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
