#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/crafting/Double_Flower_Fertilizer.h"
#include "entities/items/Dropped_Item.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using namespace std::chrono_literals;
namespace F=Double_Flower;using A=F::Fertilizer_Action;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
static void plans(){
    glm::ivec3 p(4,32,7);
    B soil=B::Grass,low=B::Tall_Grass,high=B::Air;int missing=0;
    auto read=[&](glm::ivec3 q)->std::optional<B>{
        if(q==p-glm::ivec3(0,1,0))return missing==1?std::optional<B>{}:soil;
        if(q==p)return missing==2?std::optional<B>{}:low;
        if(q==p+glm::ivec3(0,1,0))return missing==3?std::optional<B>{}:high;
        return {};
    };
    auto plan=F::fertilizer_plan(p,low,read);ck(plan.action==A::Grow&&plan.lower==F::long_grass,"grow grass across vertical border");
    for(missing=1;missing<=3;++missing)ck(F::fertilizer_plan(p,low,read).action==A::Retry,"unknown partner/soil deferred");
    missing=0;high=B::Stone;ck(F::fertilizer_plan(p,low,read).action==A::Blocked,"obstacle protected");
    high=B::Air;soil=B::Stone;ck(F::fertilizer_plan(p,low,read).action==A::Blocked,"invalid soil protected");soil=B::Grass;
    low=B::Fern;ck(F::fertilizer_plan(p,low,read).lower==F::large_fern,"fern family");
    for(B flower:{F::sunflower,F::peony,F::rose_bush}){
        low=flower;high=F::other(flower);
        for(auto q:{p,p+glm::ivec3(0,1,0)}){auto a=F::fertilizer_plan(q,q==p?low:high,read);ck(a.action==A::Duplicate&&a.lower==low&&a.base==p,"both halves duplicate only lower item");}
        high=B::Air;ck(F::fertilizer_plan(p,low,read).action==A::Blocked,"broken pair not duplicated");
    }
    ck(F::fertilizer_plan(p,F::long_grass,read).action==A::Blocked,"tall grass not duplicated");
    ck(F::fertilizer_plan(p,B::Stone,read).action==A::Not_Applicable,"other fertilizer path unchanged");
    std::cout<<"PASS common hand/automation fertilizer plans\n";
}
int main(int argc,char**argv)try{
    plans();
    if(argc==2&&std::string_view(argv[1])=="plans")return 0;
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const bool verify=argc==3&&std::string_view(argv[1])=="verify";const auto path=std::filesystem::path(argv[verify?2:1]);
    if(!verify)ck(!std::filesystem::exists(path)&&std::filesystem::create_directories(path),"fresh world");
    World_Settings s;s.name="Flower fertilizer automation";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=6.5f;s.player_y=7.f;s.player_z=16.5f;
    World_File f(path/"world.json");if(!verify)ck(f.save(s),"world");else ck(f.load(s),"loaded");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(1);
    auto deadline=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<deadline){w.update_player_position(10.5f,7,16.5f);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    const auto at=[&](int y,int z){return w.get_block_world(15,y,z);};
    struct Case{int z,y;B target;B result;int doses;};
    constexpr Case cases[]={{4,7,B::Tall_Grass,F::long_grass,1},{6,7,B::Fern,F::large_fern,1},
        {9,7,F::sunflower,F::sunflower,0},{12,8,F::other(F::peony),F::peony,0},{15,7,F::rose_bush,F::rose_bush,0},
        {18,7,B::Tall_Grass,B::Tall_Grass,2},{21,7,F::long_grass,F::long_grass,2},{24,7,B::Stone,B::Stone,2},{27,7,B::Fern,B::Fern,0}};
    if(verify){
        for(const auto& c:cases){
            auto* e=w.get_block_entity(14,c.y,c.z);
            std::cout<<"z="<<c.z<<" doses="<<(e?e->slots[0].count:-1)<<" lo="<<unsigned(at(7,c.z))<<" hi="<<unsigned(at(8,c.z))<<" meta="<<unsigned(w.get_block_meta_world(14,c.y,c.z))<<" soil="<<unsigned(at(6,c.z))<<std::endl;
            ck(e&&e->slots[0].count==c.doses,"exact saved bone meal counts");
            ck(at(7,c.z)==c.result,"exact lower target");
            if(F::part(c.result))ck(at(8,c.z)==F::other(c.result),"intact upper target");
        }
        ck(at(8,18)==B::Stone,"blocked head preserved");
        std::ifstream in(path/"dropped_items_superflat.txt");Dropped_Item_Manager d;ck(bool(in)&&d.load(in),"drops");
        int sun=0,peony=0,rose=0,doses=0;
        for(const auto& i:d.get_items()){
            if(i.stack.type==F::sunflower)sun+=i.stack.count;
            if(i.stack.type==F::peony)peony+=i.stack.count;
            if(i.stack.type==F::rose_bush)rose+=i.stack.count;
            if(i.stack.type==B::Bone_Meal)doses+=i.stack.count;
        }
        ck(sun==2&&peony==2&&rose==2&&doses==2,"exact duplication/dropping, no extra items");
        std::cout<<"PASS two growths, six flower copies, blocked targets and dropper; persisted exact counts\n";return 0;
    }
    for(const auto& c:cases){
        if(at(6,c.z)!=B::Grass)ck(w.set_block_world(15,6,c.z,B::Grass),"soil");
        const auto lower=F::part(c.target)?F::item(c.target):c.target;
        ck(w.set_block_world(15,7,c.z,lower),"plant lower");
        if(F::part(lower))ck(w.set_block_world(15,8,c.z,F::other(lower)),"plant upper");
        if(c.z==18)ck(w.set_block_world(15,8,c.z,B::Stone),"blocked grass");
        else if(!F::part(lower)&&at(8,c.z)!=B::Air)ck(w.set_block_world(15,8,c.z,B::Air),"open upper");
        ck(w.set_block_world(14,c.y,c.z,c.z==27?B::Copper_Dropper:B::Copper_Dispenser,1),"machine");
        auto* e=w.get_block_entity(14,c.y,c.z);ck(e,"machine entity");e->slots[0]={B::Bone_Meal,2};
    }
    ck(w.save_all(),"fixture saved");std::cout<<"PASS nine real machines\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
