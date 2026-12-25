#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    std::string mode=argv[1];bool early=std::string(argv[2])=="early";auto root=fs::path(argv[3]);World_File f(root/"world.json");
    if(mode=="verify"){
        std::ifstream di(root/"dropped_items_superflat.txt");Dropped_Item_Manager drops;if(di)ck(drops.load(di),"physical drops");
        std::ifstream ii(root/"inventory.txt");Inventory inv;inv.set_mode(Game_Mode::Survival);if(ii)inv.deserialize(std::string(std::istreambuf_iterator<char>(ii),{}));
        int held=0;for(size_t n=0;n<Inventory::k_panel_slot_count;++n){const auto item=inv.get_panel_slot(n);if(item.type==B::Iron_Ingot)held+=item.count;}
        if(early){
            ck(held==0&&drops.get_items().size()==1,"merged stack not picked");
            const auto& item=drops.get_items().front();std::cout<<"remaining delay "<<item.pickup_delay<<" count "<<item.stack.count<<'\n';
            ck(item.stack.type==B::Iron_Ingot&&item.stack.count==7&&item.pickup_delay>0.f,"restrictive delay persisted");
        }else ck(held==7&&drops.get_items().empty(),"all seven picked only after delay");
        std::cout<<"PASS "<<(early?"early protected":"late exact pickup")<<"\n";return 0;
    }
    ck(mode=="seed"&&fs::create_directories(root),"fresh");World_Settings s;s.name="Merged pickup delay";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=12.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"settings");
    World_Generator gen("Classic",31337,Dimension_Id::Superflat);gen.set_generation_algorithm(9);gen.set_hydrology_revision(2);Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)g.set(x,y,z,B::Stone);
    ck(f.save_chunk(0,0,0,gen.get_storage_key(),g)&&f.flush_chunks(gen.get_storage_key()),"floor");
    Dropped_Item_Manager d;d.spawn({B::Iron_Ingot,3},{17.5f,7.02f,12.5f},{0,0,0},0.f);d.spawn({B::Iron_Ingot,4},{17.6f,7.02f,12.5f},{0,0,0},5.f);
    std::ofstream out(root/"dropped_items_superflat.txt");d.save(out);ck(bool(out),"seed exact stacks");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
