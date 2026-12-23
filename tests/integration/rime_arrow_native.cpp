// Headless, production-linked projectile-owner test. Pass one new scratch
// world path; no render context or player world is used.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <thread>

namespace fs=std::filesystem;
using B=Block_Types;
using Mark=Rime_Archer::Arrow_Mark;
using namespace std::chrono_literals;

int main(int argc,char** argv){
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const auto path=fs::absolute(argv[1]);
    assert(!fs::exists(path)&&fs::create_directories(path));
    World_Settings st;st.seed=31337;st.dimension="superflat";st.generation_algorithm=9;
    World_File file(path/"world.json");assert(file.save(st));
    auto generator=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);
    generator->set_generation_algorithm(9);
    Chunk_Manager chunks(1,false);
    chunks.set_world_generator(generator);chunks.set_world_storage(file,generator->get_storage_key());
    chunks.set_vertical_radius(1);
    const auto* atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");assert(atlas);chunks.set_texture_atlas(*atlas);
    constexpr glm::vec3 feet{12.5f,8.f,8.5f},origin{6.5f,9.15f,8.5f},velocity{24.f,0.f,0.f};
    const auto ready_by=std::chrono::steady_clock::now()+30s;
    while(!chunks.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<ready_by){
        chunks.update_player_position(feet.x,feet.y,feet.z);std::this_thread::sleep_for(9ms);
    }
    assert(chunks.is_chunk_loaded(0,0,0));
    const auto set=[&](int x,int y,int z,B type){
        if(chunks.get_block_world(x,y,z)!=type)assert(chunks.set_block_world(x,y,z,type));
        assert(chunks.get_block_world(x,y,z)==type);
    };
    for(int x=5;x<=15;++x)for(int z=7;z<=9;++z){
        set(x,7,z,B::Stone);
        for(int y=8;y<=11;++y)set(x,y,z,B::Air);
    }
    const auto next_hit=[&](Dropped_Item_Manager& items,const Projectile_Trace& trace={}){
        for(int i=0;i<30;++i){
            items.update(.025f,chunks,feet,1.8f,nullptr,trace);
            const auto out=items.take_thrown_hits();
            if(!out.empty()){
                assert(out.size()==1&&items.take_thrown_hits().empty());
                return out.front();
            }
        }
        assert(false&&"projectile produced no collision");
        return Thrown_Hit{};
    };
    const Item_Stack arrow{B::Arrow,1};
    const float damage=4.f;
    {
        Dropped_Item_Manager stock,glacial;
        assert(stock.spawn_thrown(arrow,origin,velocity,true,damage));
        assert(glacial.spawn_thrown(arrow,origin,velocity,true,damage,false,false,Mark::Rime));
        const auto before=next_hit(stock),after=next_hit(glacial);
        assert(before.entity&&before.hostile&&!before.automated&&before.type==B::Arrow&&before.damage==damage);
        assert(before.position.x>12.f&&before.position.x<12.5f&&before.position==after.position);
        assert(after.entity&&after.hostile&&!after.automated&&!after.guardian&&after.type==B::Arrow&&after.damage==damage);
        assert(before.arrow_mark==Mark::None&&after.arrow_mark==Mark::Rime);
    }
    {
        for(int y=8;y<=10;++y)for(int z=7;z<=9;++z)set(9,y,z,B::Stone);
        Dropped_Item_Manager shielded;
        assert(shielded.spawn_thrown(arrow,origin,velocity,true,damage,false,false,Mark::Rime));
        const auto hit=next_hit(shielded);
        assert(!hit.entity&&hit.hostile&&hit.type==B::Arrow&&hit.position.x<9.f&&hit.arrow_mark==Mark::None);
        for(int y=8;y<=10;++y)for(int z=7;z<=9;++z)set(9,y,z,B::Air);
    }
    {
        Dropped_Item_Manager dispenser;
        assert(!dispenser.spawn_thrown(arrow,origin,velocity,true,damage,true,false,Mark::Rime));
        assert(!dispenser.spawn_thrown(arrow,origin,velocity,false,damage,false,false,Mark::Rime));
        assert(!dispenser.spawn_thrown(arrow,origin,velocity,true,damage,false,true,Mark::Rime));
        assert(!dispenser.spawn_thrown({B::Arrow,2},origin,velocity,true,damage,false,false,Mark::Rime));
        assert(!dispenser.spawn_thrown({B::Weakness_Splash,1},origin,velocity,true,0,false,false,Mark::Rime));
        assert(!dispenser.spawn_thrown({B::Might_Arrow,1},origin,velocity,true,damage,false,false,Mark::Rime));
        assert(dispenser.spawn_thrown(arrow,origin,velocity,false,damage,true));
        const auto hit=next_hit(dispenser);
        assert(hit.entity&&hit.hostile&&hit.automated&&!hit.guardian&&hit.type==B::Arrow&&hit.arrow_mark==Mark::None);
        Dropped_Item_Manager potion;
        assert(potion.spawn_thrown({B::Weakness_Splash,1},origin,velocity));
        const auto mob_trace=[](glm::vec3 from,glm::vec3 dir,float range,bool guardian){
            assert(!guardian);
            const float hit=(10.5f-from.x)/dir.x;
            return hit>=0.f&&hit<=range?hit:-1.f;
        };
        const auto unrelated=next_hit(potion,mob_trace);
        assert(unrelated.entity&&!unrelated.hostile&&!unrelated.automated&&unrelated.type==B::Weakness_Splash&&
               unrelated.arrow_mark==Mark::None);
    }
    {
        Dropped_Item_Manager items;
        items.spawn({B::Stone,3},{7.5f,8.f,9.5f},{});
        std::ostringstream baseline;items.save(baseline);
        assert(baseline&&baseline.str().starts_with("OC_DROPS 1 1\n"));
        assert(items.spawn_thrown(arrow,origin,velocity,true,damage));
        assert(items.spawn_thrown(arrow,origin,velocity,true,damage,false,false,Mark::Rime));
        assert(items.spawn_thrown({B::Weakness_Splash,1},origin,velocity));
        std::ostringstream current;items.save(current);
        assert(current&&current.str()==baseline.str()); // no flight state leaks into normal drop records
        Dropped_Item_Manager reopened;
        std::istringstream saved(current.str());assert(reopened.load(saved));
        std::ostringstream checked;reopened.save(checked);
        assert(checked&&checked.str()==baseline.str());
    }
    std::cout<<"PASS production projectile owner: stock/Rime direct hits match damage and path; wall strips mark; "
              "source guards and regular dispenser/potion preserved; all in-flight rows excluded from save\n";
}
