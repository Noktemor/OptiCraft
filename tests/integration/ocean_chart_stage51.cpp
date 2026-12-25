#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include "world/blocks/Container_Session.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/structures/Ocean_Regions.h"
#include "world/survey/Ocean_Chart.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <thread>

using B=Block_Types;using V=glm::ivec3;using R=Inventory::Exchange_Result;
constexpr int x=4855,z=-1558;
void load(Chunk_Manager& world,V p) {
    const auto c=world.get_chunk_coords_for_world(p.x,p.y,p.z);
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(30);
    while(!world.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<until){
        world.update_player_position(p.x+.5f,p.y+.5f,p.z+.5f);
        std::this_thread::sleep_for(std::chrono::milliseconds(6));
    }
    assert(world.is_chunk_loaded(c.x,c.y,c.z));
}
int main(int argc,char** argv){
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    constexpr uint32_t seed=31337;
    auto gen=std::make_shared<World_Generator>("Classic",seed,Dimension_Id::Overworld);
    gen->set_generation_algorithm(6);
    gen->set_classic_landmarks(true);
    const auto target=gen->locate_ocean_landmark(x,z);
    assert(target&&gen->locate_ocean_landmark(x,z)==target);
    const auto p=*target;
    const auto distance=[&](int a,int b){const int64_t dx=a-x,dz=b-z;return dx*dx+dz*dz;};
    const auto found_d=distance(p.x,p.z);
    assert(found_d<=4096ll*4096);
    // Enumerate all possible regular sites closer than the chosen centre,
    // comparing against the independently used monster home predicate.
    using namespace Ocean_Regions;
    for(int cz=Ocean_Regions::floor_div(z-4096,cell_size);cz<=Ocean_Regions::floor_div(z+4096,cell_size);++cz)
      for(int cx=Ocean_Regions::floor_div(x-4096,cell_size);cx<=Ocean_Regions::floor_div(x+4096,cell_size);++cx){
        if(!candidate(seed,cx,cz))continue;
        const auto [wx,wz]=centre(seed,cx,cz);
        if(distance(wx,wz)>=found_d)continue;
        assert(!gen->ocean_jelly_origin(wx,gen->get_height(wx,wz)+2,wz));
      }
    const auto base=gen->ocean_jelly_origin(p.x,p.y+6,p.z);
    assert(base);
    assert(!gen->locate_ocean_landmark(INT32_MAX,0));
    World_Generator flat("Classic",seed,Dimension_Id::Superflat);
    World_Generator end("Classic",seed,Dimension_Id::End);
    assert(!flat.locate_ocean_landmark(x,z)&&!end.locate_ocean_landmark(x,z));
    std::optional<V> chest;
    for(const V d:{V{12,5,24},V{24,5,24},V{24,6,24},V{36,5,24}}){
        const auto q=*base+d;
        if(gen->ocean_chest_at(q.x,q.y,q.z)){chest=q;break;}
    }
    assert(chest);
    const auto path=std::filesystem::path(argv[1]);std::filesystem::create_directories(path);
    const World_File file(path/"world.json");World_Settings settings;settings.seed=seed;settings.generation_algorithm=6;settings.classic_landmarks=true;
    assert(file.save(settings));
    Chunk_Manager world(1,false);world.set_world_generator(gen);world.set_world_storage(file,gen->get_storage_key());world.set_vertical_radius(1);
    load(world,*chest);
    assert(world.get_block_world(chest->x,chest->y,chest->z)==B::Chest);
    assert(world.get_block_entity(chest->x,chest->y,chest->z));
    std::cout<<"PASS nearest real temple or ruin at "<<p.x<<","<<p.z<<"; generated chest at "<<chest->x<<","<<chest->y<<","<<chest->z<<std::endl;

    Survey_Map::Store store;
    const uint32_t legacy=store.try_create(0,3,5)->id;
    std::stringstream old;assert(store.save(old)&&old.str().starts_with("MAP1"));
    Survey_Map::Store restored;assert(restored.open(old)&&!restored.find(legacy)->landmark_world());

    const auto id=store.stage_id();
    Inventory bag;
    assert(Ocean_Chart::buy(bag,store,p.x,p.z)==R::Insufficient&&store.stage_id()==id&&store.size()==1);
    for(std::size_t i=0;i<bag.get_panel_slot_count();++i)*bag.get_panel_slot_mutable(i)={B::Stone,64};
    *bag.get_panel_slot_mutable(0)={Ocean_Chart::currency,Ocean_Chart::price+1};
    *bag.get_panel_slot_mutable(1)={Ocean_Chart::compass,2};
    assert(Ocean_Chart::buy(bag,store,p.x,p.z)==R::Full&&store.stage_id()==id&&bag.has_resource(Ocean_Chart::currency,Ocean_Chart::price+1));
    *bag.get_panel_slot_mutable(9)={};
    assert(Ocean_Chart::buy(bag,store,INT32_MAX,INT32_MAX)==R::Rejected&&bag.has_resource(Ocean_Chart::currency,Ocean_Chart::price+1)&&store.stage_id()==id);
    assert(Ocean_Chart::buy(bag,store,p.x,p.z)==R::Success&&bag.has_resource(Ocean_Chart::currency,1)&&!bag.has_resource(Ocean_Chart::currency,2));
    const auto issued=bag.get_panel_slot(9);
    assert(issued.type==k_filled_survey_map&&issued.count==1&&issued.survey_id==id);
    const auto* map=store.find(id);
    assert(map&&(map->landmark_world()==std::pair{p.x,p.z})&&map->contains(Survey_Map::floor_div(p.x,4),Survey_Map::floor_div(p.z,4)));
    auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);
    table.slots[6]=issued;table.slots[1]={k_blank_survey_map,1};
    Container_Session craft;craft.open(table);craft.click_slot(craft.get_output_slot_index(),bag);
    assert(craft.get_carried().survey_id==id&&table.slots[6].survey_id==id&&store.size()==2);
    std::stringstream v2;
    assert(store.save(v2)&&v2.str().starts_with("MAP2"));
    assert(restored.open(v2)&&!restored.find(legacy)->landmark_world()&&restored.find(id)->landmark_world()==map->landmark_world());
    std::string invalid=v2.str();
    const auto offset=12+20+Survey_Map::pixel_count*4+16;
    invalid[offset]=char(0xff);
    std::istringstream corrupted(invalid);
    assert(!restored.open(corrupted)&&restored.find(id)->landmark_world()==map->landmark_world());
    Inventory recovered;recovered.deserialize(bag.serialize());
    assert(recovered.get_panel_slot(9).survey_id==id);
    for(auto lang:{"ru","en"}){
        assert(Localization::get().set_language(lang));
        assert(tr("survey.ocean_chart")!=(std::string("survey.ocean_chart")));
    }
    std::cout<<"PASS insufficient funds/full/refused lookup preserve balance, one persisted chart ID, shared copy, MAP1/MAP2 and both locales"<<std::endl;
}
