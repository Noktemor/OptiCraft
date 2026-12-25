#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/progression/Material_Advancements.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
int main(int argc,char** argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    if(argc==2&&std::string(argv[1])=="native"){
        using namespace Advancements;
        Inventory inv;inv.set_mode(Game_Mode::Survival);
        for(size_t i=0;i<inv.get_panel_slot_count();++i)*inv.get_panel_slot_mutable(i)={};
        auto* hot=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
        *hot={B(87),1};inv.select_index(0);inv.swap_offhand();
        ck(inv.offhand().type==B(87),"stone pick offhand");
        *hot={B(92),1};
        *inv.get_panel_slot_mutable(3)={B::Cobblestone,1};
        Item_Stack armor{B::Diamond_Boots,1};ck(inv.equip_armor_from(armor)&&armor.is_empty(),"equipped armor");
        inv.set_carried_stack({B::Lava_Bucket,1});inv.click_craft_slot(0);
        ck(inv.get_craft_slot(0).type==B::Lava_Bucket,"craft grid lava");
        inv.set_carried_stack({B::Iron_Helmet,1});
        Ledger ledger;
        inv.for_each_owned_stack([&](const Item_Stack& stack){
            auto id=Material::for_item(stack.type);if(id!=Id::Count)ledger.earn(id,9);
        });
        ck(ledger.day(Id::Stone_Pick)&&ledger.day(Id::Iron_Pick)&&ledger.day(Id::Cobblestone)&&
           ledger.day(Id::Diamond_Armor)&&ledger.count()==4,"owned inventory, offhand and equipped");
        ck(!ledger.day(Id::Lava_Bucket)&&!ledger.day(Id::Iron_Armor),"exclude previews and cursor");
        inv.click_panel_slot(4);ck(!inv.has_carried_stack(),"committed cursor");
        inv.click_craft_slot(0);inv.click_panel_slot(5);
        inv.for_each_owned_stack([&](const Item_Stack& stack){
            auto id=Material::for_item(stack.type);if(id!=Id::Count)ledger.earn(id,10);
        });
        ck(ledger.day(Id::Iron_Armor)==10&&ledger.day(Id::Lava_Bucket)==10&&ledger.count()==6,"award only after committed slots");
        std::cout<<"PASS committed hotbar, storage, offhand, armor; transient recipe and cursor excluded\n";return 0;
    }
    ck(argc==3&&std::string(argv[1])=="seed","fixture args");
    const std::filesystem::path path(argv[2]);ck(!std::filesystem::exists(path)&&std::filesystem::create_directories(path),"disposable world");
    World_Settings s;s.name="Material progression";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=17.f;s.player_z=16.5f;s.day_time=.3f;
    World_File file(path/"world.json");ck(file.save(s),"world");
    World_Generator g("Classic",31337,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    const auto key=g.get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=16;++y)b.set(x,y,z,B::Stone);
    ck(file.save_chunk(0,0,0,key,b)&&file.flush_chunks(key),"arena");
    std::cout<<"PASS seeded disposable inventory arena\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
