#include "entities/items/Water_Splash.h"
#include "world/crafting/Infusion.h"
#include "physics/Fire_Simulation.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/chunks/Chunk.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <thread>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using V=glm::vec3;using namespace std::chrono_literals;
namespace S=Block_Entity_Slots;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr std::array<glm::ivec3,5> fires={glm::ivec3(9,7,12),{8,7,11},{17,8,10},{17,7,10},{23,7,10}};
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    const auto item=Water_Splash::item;
    ck(get_block_props(item).name=="Splash Water Flask"&&max_stack_for(item)==1&&!is_potion(item)&&!is_drinkable(item),"real registry, no fake effect");
    auto station=Block_Entity::make(Block_Entity_Type::Infusion_Station);
    for(auto i:S::infusion_vessels)station.slots[i]={B::Water_Flask,1};
    station.slots[S::infusion_reagent]={B::Gunpowder,1};
    ck(!Infusion::tick(station,20),"no free brew");
    station.slots[S::infusion_fuel]={B::Cinder_Salt,1};
    ck(!Infusion::tick(station,.05f)&&Infusion::tick(station,20),"fuel and batch");
    for(auto i:S::infusion_vessels)ck(station.slots[i].type==item&&station.slots[i].count==1,"three unique flasks");
    ck(station.slots[S::infusion_reagent].is_empty()&&station.brew_charges==19,"one spent reagent and charge");
    ck(Infusion::batch_result(item,B::Fermented_Spider_Eye)==B::Weakness_Splash&&Infusion::batch_result(item,B::Gunpowder)==B::Air,"corruption and no repeated brew");
    ck(Water_Splash::reaches({0,1,0},{3,0,0},1.8f,[](V,V){return true;}),"near body");
    ck(!Water_Splash::reaches({0,1,0},{5,0,0},1.8f,[](V,V){return true;})&&
       !Water_Splash::reaches({0,1,0},{3,0,0},1.8f,[](V,V){return false;}),"distance and obstruction");
    const std::string_view mode=argv[1];const auto root=std::filesystem::absolute(argv[2]);
    World_File f(root/"world.json");
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    if(mode=="verify"){
        World_Settings world;ck(f.load(world)&&world.player_burn_v1==0,"self-quench cleared tail");
        Chunk_Block_Grid b;ck(f.load_chunk(0,0,0,key,b),"section saved");
        ck(b.get(25,7,12)==B::Air,"self-quench fire cleared");
        for(size_t i=0;i<fires.size();++i){auto p=fires[i];ck(b.get(p.x,p.y,p.z)==(i==4?B::Fire:B::Air),"exact durable extinguish");}
        ck(b.get(18,8,10)==B::Stone,"wall intact");
        std::ifstream in(root/"fires_superflat.txt");int x,y,z,n;unsigned tracking=0;
        while(in>>x>>y>>z>>n)if(x==23&&y==7&&z==10)++tracking;else ck(false,"doused record removed");
        ck(tracking==1,"distant tracking kept");
    }else{
        ck((mode=="seed"||mode=="native")&&std::filesystem::create_directories(root),"fresh world");
        World_Settings s;s.name="Water Splash";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=8.5f;s.player_y=7.f;s.player_z=12.5f;s.day_time=.5f;ck(f.save(s),"world");
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
        for(auto p:fires)b.set(p.x,p.y,p.z,B::Fire);
        for(int y=7;y<=10;++y)b.set(18,y,10,B::Stone);
        ck(f.save_chunk(0,0,0,key,b)&&f.flush_chunks(key),"fixture");
        std::ofstream out(root/"fires_superflat.txt");for(auto p:fires)out<<p.x<<" "<<p.y<<" "<<p.z<<" 60\n";out.close();
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    auto end=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<end){w.update_player_position(12,7,10);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(mode=="verify"){
        auto* e=w.get_block_entity(15,8,10);ck(e&&e->slots[0].is_empty(),"dispenser spent exactly one");
        std::cout<<"PASS exact saved fire cells, tracked distant fire, empty dispenser\n";return 0;
    }
    if(mode=="seed"){
        ck(w.set_block_world(15,8,10,B::Copper_Dispenser,1),"real dispenser");auto* e=w.get_block_entity(15,8,10);ck(e,"entity");e->slots[0]={item,1};ck(w.save_all(),"save dispenser");return 0;
    }
    Fire_Simulation fsm;std::ifstream in(root/"fires_superflat.txt");fsm.load(in);
    unsigned count=0;for(auto p:Water_Splash::cells({8.5f,7.2f,12.5f}))count+=fsm.extinguish(p,w);
    ck(count==2,"two adjacent actual flames doused");count=0;
    for(auto p:Water_Splash::cells({17.8f,8.2f,10.5f}))count+=fsm.extinguish(p,w);
    ck(count==2&&w.get_block_world(23,7,10)==B::Fire&&w.get_block_world(18,8,10)==B::Stone,"second splash, wall and distant fire unaffected");
    ck(!fsm.extinguish({100000,7,10},w)&&!fsm.extinguish({17,7,10},w),"unknown and repeated no-op");
    std::ostringstream s;fsm.save(s);ck(s.str()=="23 7 10 60\n","only distant record remains");
    std::cout<<"PASS real three-vessel brew, four exact flame edits, owner journal, distance/occlusion and missing/repeated controls\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
