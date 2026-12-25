#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "world/decoration/Item_Frames.h"
#include "entities/items/Dropped_Item.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    bool verify=argc==3;const auto root=std::filesystem::path(argv[verify?2:1]);
    if(verify){
        Item_Frames frames;ck(frames.open(root/"item_frames.txt")&&frames.frames().empty(),"wide painting detached altogether");
        Dropped_Item_Manager drops;std::ifstream loot(root/"dropped_items.txt");ck(bool(loot)&&drops.load(loot),"item save");
        int n=0;for(const auto& d:drops.get_items())if(d.stack.type==B::Wall_Art)n+=d.stack.count;
        ck(n==1,"one physical painting dropped");std::cout<<"PASS one painting detached, exactly one item\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"new world");
    World_Settings s;s.name="Wide wall art";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";
    s.has_player_position=true;s.player_x=10.5f;s.player_y=705.f;s.player_z=14.5f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    for(int x=9;x<=12;++x)for(int y=1;y<=4;++y)c.set(x,y,11,B::Stone);
    ck(f.save_chunk(0,22,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"platform and wall");
    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Wall_Art,1};
    std::ofstream bag(root/"inventory.txt");bag<<inv.serialize();ck(bool(bag),"painting item");
    std::cout<<"PASS wide painting arena\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
