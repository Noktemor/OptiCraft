#include "world/survey/Survey_Map.h"
#include "entities/player/Inventory.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/chunks/Chunk.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <thread>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    const std::string_view mode=argv[1];const auto root=std::filesystem::absolute(argv[2]);
    const unsigned dim=unsigned(Dimension_Id::Superflat);
    Survey_Map::Store maps;
    if(mode=="verify"){
        std::ifstream file(root/"survey_maps.bin",std::ios::binary);ck(file&&maps.open(file),"saved chart archive");
        ck(maps.size()==5&&maps.stage_id()==6,"precisely four new records");
        for(unsigned i=1;i<=5;++i){const auto* m=maps.find(i);ck(m&&m->dimension==dim&&m->zoom==i-1&&m->span()==(192<<int(i-1)),"exact zoom and span");}
        ck(maps.find(1)->colors[0]==0xff334455u,"original archived pixel preserved");
        std::ifstream in(root/"inventory.txt");ck(bool(in),"inventory");Inventory bag;bag.deserialize(std::string{std::istreambuf_iterator<char>(in),{}});
        unsigned papers=0,chart=0;auto visit=[&](const Item_Stack& s){
            if(s.type==B::Paper)papers+=s.count;
            if(s.type==k_filled_survey_map){ck(s.survey_id==5&&s.custom_name=="Route map","only final chart, same name");chart+=s.count;}
        };
        for(size_t i=0;i<bag.get_panel_slot_count();++i)visit(bag.get_panel_slot(i));
        for(size_t i=0;i<Inventory::k_craft_size;++i)visit(bag.get_craft_slot(i));
        visit(bag.get_carried_stack());
        // The workbench grid is an owned durable block entity; closing it
        // returns only the cursor, not the paper ring or the chart in its centre.
        World_File f(root/"world.json");World_Settings settings;ck(f.load(settings),"saved world");
        auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);
        Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,gen->get_storage_key());w.set_vertical_radius(1);
        auto end=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,7,12);std::this_thread::sleep_for(5ms);}
        ck(w.is_chunk_loaded(0,0,0),"loaded workbench section");
        const auto* e=w.get_block_entity(8,7,10);ck(e&&e->slots.size()==9,"saved workbench");
        for(const auto& slot:e->slots)visit(slot);
        ck(papers==8&&chart==1&&e->slots[4].survey_id==5,"fifth recipe refused without payment");
        std::cout<<"PASS real four paid map upgrades, five identities, one final chart with name, eight excess paper retained\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Survey Levels";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=12.5f;s.day_time=.5f;
    World_File f(root/"world.json");ck(f.save(s),"world");
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);
    const auto key=gen->get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
    b.set(8,7,10,B::Stone);ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"floor");
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    auto end=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,7,12);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0)&&w.set_block_world(8,7,10,B::Crafting_Table),"real workbench");
    auto* e=w.get_block_entity(8,7,10);ck(e&&e->slots.size()==9,"workbench entity");
    for(auto& slot:e->slots)slot={B::Paper,5};
    e->slots[4]={k_filled_survey_map,1};e->slots[4].survey_id=1;e->slots[4].custom_name="Route map";
    ck(w.save_all(),"workbench saved");
    auto* m=maps.try_create(dim,8,12);ck(m&&m->id==1,"local map");m->colors.fill(0xff334455u);
    std::ofstream out(root/"survey_maps.bin",std::ios::binary);ck(maps.save(out),"map archive");
    std::cout<<"PASS seeded real workbench with 40 paper and ordinary map\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
