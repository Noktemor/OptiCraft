#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1];const std::filesystem::path root(argv[2]);
    if(mode=="verify_dig"){
        World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
        World_File f(root/"world.json");Chunk_Block_Grid c;
        ck(f.load_chunk(0,0,0,g.get_storage_key(),c),"saved section");
        ck(c.get(16,6,16)==B::Air&&c.get(16,5,16)==B::Dirt&&c.get(17,6,16)==B::Stone,"only the intended block beneath the player mined");
        std::cout<<"PASS exact block beneath player mined and persisted.\n";return 0;
    }
    if(mode=="verify"){
        std::ifstream i(root/"inventory.txt");ck(bool(i),"inventory");
        Inventory inv;inv.set_mode(Game_Mode::Survival);inv.deserialize(std::string(std::istreambuf_iterator<char>(i),{}));
        ck(inv.get_armor_slot(1).is_empty()&&inv.get_armor_slot(2).type==B::Iron_Leggings&&inv.get_armor_slot(3).type==B::Gold_Boots,"only chest unequipped");
        unsigned found=0;for(size_t n=0;n<inv.get_panel_slot_count();++n){auto item=inv.get_panel_slot(n);if(item.type==B::Leather_Chestplate){ck(item.leather_color==0x01d83084&&item.damage==3&&item.custom_name=="Test dye","saved dyed item unchanged");found+=item.count;}}
        ck(found==1,"one chestplate, no dup");std::cout<<"PASS saved armor after visual removal.\n";return 0;
    }
    ck(mode=="seed"&&!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"new fixture");
    World_Settings s;s.name="Player armor";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=16.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    ck(file.save_chunk(0,0,0,g.get_storage_key(),c)&&file.flush_chunks(g.get_storage_key()),"flat stone");
    Inventory inv;inv.set_mode(Game_Mode::Survival);Item_Stack chest{B::Leather_Chestplate,1,3};chest.leather_color=0x01d83084;chest.custom_name="Test dye";
    Item_Stack legs{B::Iron_Leggings,1},boots{B::Gold_Boots,1};
    for(auto* item:{&chest,&legs,&boots})ck(inv.equip_armor_from(*item),"armor");
    std::ofstream bag(root/"inventory.txt");bag<<inv.serialize();ck(bool(bag),"inventory");
    std::cout<<"PASS seeded dyed chestplate, iron leggings, golden boots.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
