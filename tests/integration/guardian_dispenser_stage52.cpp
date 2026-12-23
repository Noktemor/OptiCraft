#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <string_view>
#include <thread>
using B=Block_Types;
using V=glm::ivec3;
struct Case {int x, y, meta, count; bool iron, incomplete, dropper;};
constexpr int y=148,z=10;
constexpr Case cases[]{{7,y,1,2,false,false,false},{12,y,1,1,true,false,false},
                       {17,y+1,5,1,true,false,false},{21,y,1,1,true,true,false},
                       {25,y,1,1,false,false,true}};
int main(int argc,char** argv){
    assert(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const bool setup=std::string_view(argv[1])=="setup";
    const auto path=std::filesystem::path(argv[2]);
    std::filesystem::create_directories(path);
    const World_File file(path/"world.json");
    World_Settings st;st.name="AutoTest";st.seed=31337;st.generation_algorithm=6;
    st.has_player_position=true;st.player_x=16.5f;st.player_y=y;st.player_z=6.5f;
    if(setup)assert(file.save(st));
    auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Overworld);
    gen->set_generation_algorithm(6);
    Chunk_Manager w(2,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
    const auto loaded=[&](V p){
        const auto c=w.get_chunk_coords_for_world(p.x,p.y,p.z);
        return w.is_chunk_loaded(c.x,c.y,c.z);
    };
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(35);
    while((!loaded({6,y,z})||!loaded({27,y,z}))&&std::chrono::steady_clock::now()<until){
        w.update_player_position(15.5f,y,9.5f);
        std::this_thread::sleep_for(std::chrono::milliseconds(6));
    }
    assert(loaded({6,y,z})&&loaded({27,y,z}));
    const auto put=[&](V p,B b,int meta=0){
        if(w.get_block_world(p.x,p.y,p.z)!=b||w.get_block_meta_world(p.x,p.y,p.z)!=meta)
            assert(w.set_block_world(p.x,p.y,p.z,b,meta));
    };
    const auto get=[&](V p){return w.get_block_world(p.x,p.y,p.z);};
    if(setup){
        for(int x=6;x<=27;++x)for(int zz=8;zz<=12;++zz)
            for(int yy=y-3;yy<=y+2;++yy)put({x,yy,zz},yy==y-3?B::Stone:B::Air);
        put({16,y-1,6},B::Stone);
        put({16,y,6},B::Air);
        put({16,y+1,6},B::Air);
    }
    for(const auto c:cases){
        const V p(c.x,c.y,z),head(c.x+(c.meta==1?1:0),y,z);
        const B source=c.dropper?B::Copper_Dropper:B::Copper_Dispenser;
        const B material=c.iron?B::Iron_Block:B::Snow_Block;
        const V body=head-V(0,1,0),foot=head-V(0,2,0);
        const bool built=!c.incomplete&&!c.dropper;
        if(setup){
            put(p,source,c.meta);
            auto* e=w.get_block_entity(p.x,p.y,p.z);assert(e);
            e->slots[0]={B::Carved_Pumpkin,c.count};
            put(body,material);put(foot,material);
            if(c.iron){
                put(body-V(0,0,1),material);
                if(!c.incomplete)put(body+V(0,0,1),material);
            }
        }else{
            assert(get(p)==source);
            const auto* e=w.get_block_entity(p.x,p.y,p.z);assert(e);
            const int remaining=c.count-(c.incomplete?0:1);
            if(!remaining)assert(e->slots[0].is_empty());
            else assert(e->slots[0].type==B::Carved_Pumpkin&&e->slots[0].count==remaining);
            assert(get(head)==B::Air&&get(body)==(built?B::Air:material)&&get(foot)==(built?B::Air:material));
            if(c.iron){
                assert(get(body-V(0,0,1))==(built?B::Air:material));
                assert(get(body+V(0,0,1))==B::Air);
            }
        }
    }
    if(setup)assert(w.save_all());
    else std::cout<<"PASS three body transactions, one unbuilt frame, one unbuilt dropper frame and exact saved inventory."<<std::endl;
}
