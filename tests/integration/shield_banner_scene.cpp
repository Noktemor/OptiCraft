#include "world/blocks/Shield_Banner_Rules.h"
#include "world/storage/World_File.h"
#include "world/storage/Inventory_Codec.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/player/Inventory.h"
#include "entities/player/Player_Vitals.h"
#include "mobs/Wild_Mob_Save.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char* why){if(!b)throw std::runtime_error(why);}
int main(int argc,char**argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1],hand=argv[2];const bool off=hand=="off";ck(hand=="main"||off,"hand");
    const std::filesystem::path root=argv[3];World_File file(root/"world.json");World_Settings s;
    if(mode=="verify"){
        ck(file.load(s)&&s.player_vitals&&s.player_vitals->health==14,"one actual unblocked six HP strike saved");
        std::ifstream input(root/"inventory.txt");ck(bool(input),"inventory");std::string bytes{std::istreambuf_iterator<char>(input),{}};
        Inventory inv;inv.set_mode(Game_Mode::Survival);inv.deserialize(bytes);
        auto item=off?inv.offhand():inv.get_selected_stack();
        ck(item.type==B(Shield_Banner::first+37)&&item.count==1&&item.damage==7,"decorated shield exact raw+1 wear");
        std::cout<<"PASS saved health 14 and shield damage 7 in "<<hand<<" hand.\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fixture");
    s.name="Axe shield contact";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;
    s.player_x=9.5f;s.player_y=705;s.player_z=14.5f;s.player_vitals=Player_Vitals::State{};s.player_vitals->food=16;s.player_vitals->saturation=0.f;
    ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    ck(file.save_chunk(0,22,0,g.get_storage_key(),b)&&file.flush_chunks(g.get_storage_key()),"arena");
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    *inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B(Shield_Banner::first+37),1};
    if(off)inv.swap_offhand();
    std::ofstream inv_out(root/"inventory.txt");inv_out<<inv.serialize();ck(bool(inv_out),"seed shield");
    W::Record guard;guard.group=W::Group::Hostile;guard.kind=W::heathwatch_guard_kind_id;guard.tier=2;guard.hp=24;guard.custom_name="Shield test guard";guard.position={9.5f,705,9.5f};
    std::ofstream mobs(root/"wild_mobs.txt");mobs<<W::magic<<'\n';W::write(mobs,guard);ck(bool(mobs),"seed guard");
    std::cout<<"PASS shield test guard and "<<hand<<" hand shield.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
