#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path path=argv[2];const std::string mode=argv[1];
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    auto encoded=Player_Book::encode({"Expedition log",{"Cross the valley","","Home at the river"}});
    ck(encoded.has_value(),"original payload");
    if(mode=="verify"){
        std::ifstream in(path/"inventory.txt");ck(bool(in),"saved inventory");std::string bytes{std::istreambuf_iterator<char>(in),{}};
        inv.deserialize(bytes);std::array<int,3> count{};int blank=0;
        const auto visit=[&](const Item_Stack& item){
            if(item.type==k_draft_book)blank+=item.count;
            if(item.type==k_signed_book){
                ck(item.book&&item.book->substr(1)==encoded->substr(1),"identical title and pages");
                const auto gen=Player_Book::generation(*item.book);ck(gen<3,"generation valid");count[gen]+=item.count;
            }
        };
        for(size_t i=0;i<inv.get_panel_slot_count();++i)visit(inv.get_panel_slot(i));
        for(size_t i=0;i<Inventory::k_craft_size;++i)visit(inv.get_craft_slot(i));
        visit(inv.get_carried_stack());
        ck(count==std::array<int,3>{1,1,0}&&blank==0,"one original and one first copy; one draft consumed");
        std::cout<<"PASS real inventory copy persisted, exact generation and no duplicate.\n";return 0;
    }
    ck(mode=="seed"&&!std::filesystem::exists(path)&&std::filesystem::create_directories(path),"fixture");
    World_Settings s;s.name="Book copy";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension="superflat";s.game_mode="survival";s.player_x=8.5f;s.player_y=7.f;s.player_z=12.5f;s.has_player_position=true;
    World_File world(path/"world.json");ck(world.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)grid.set(x,6,z,B::Stone);
    ck(world.save_chunk(0,0,0,g.get_storage_key(),grid)&&world.flush_chunks(g.get_storage_key()),"ground");
    Item_Stack original{k_signed_book,1};original.book=std::make_shared<const std::string>(*encoded);
    *inv.get_panel_slot_mutable(0)=original;inv.click_panel_slot(0);inv.click_craft_slot(0);
    *inv.get_panel_slot_mutable(0)={k_draft_book,1};inv.click_panel_slot(0);inv.click_craft_slot(1);
    ck(inv.get_carried_stack().is_empty(),"craft seeded");
    std::ofstream out(path/"inventory.txt");out<<inv.serialize();ck(bool(out),"inventory");
    std::cout<<"PASS seeded original and one blank in 2x2 crafting grid.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
