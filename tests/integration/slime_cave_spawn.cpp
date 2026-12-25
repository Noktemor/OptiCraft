#include "mobs/Mobs_Update.h"
#include "mobs/Slime_Habitat.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>

using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char* why){if(!b)throw std::runtime_error(why);}
int main(int argc,char** argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::absolute(argv[1]);
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh fixture root");
    constexpr uint32_t seed=31337;
    auto g=std::make_shared<World_Generator>("Classic",seed,Dimension_Id::Overworld);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    auto pick=[&](bool chosen){
        for(int x=-4;x<=4;++x)for(int z=-4;z<=4;++z){
            const int wx=x*32+16,wz=z*32+16;
            if(Slime_Habitat::slime_column(seed,wx,wz)==chosen&&g->get_height(wx,wz)>65)
                return glm::ivec2(x,z);
        }
        throw std::runtime_error("fixture column not found");
    };
    const auto yes=pick(true),no=pick(false);
    auto lane=[&](const char* label,glm::ivec2 key,int y,bool flooded,bool want,bool lit=false){
        const auto path=root/label;ck(std::filesystem::create_directories(path),"fresh world");
        World_Settings st;st.seed=seed;st.name=label;st.generation_algorithm=9;st.hydrology_revision=2;
        st.dimension="overworld";World_File f(path/"world.json");ck(f.save(st),"world settings");
        Chunk_Block_Grid grid;
        const int cy=y/32,ly=y%32;
        for(int yy=0;yy<32;++yy)for(int z=0;z<32;++z)for(int x=0;x<32;++x)
            grid.set(x,yy,z,(yy>=ly&&yy<ly+6&&x>=2&&x<=29&&z>=2&&z<=29)?
                (flooded?B::Water:B::Air):(lit&&yy==ly-1?B::Glowstone:B::Stone));
        ck(f.save_chunk(key.x,cy,key.y,g->get_storage_key(),grid)&&f.flush_chunks(g->get_storage_key()),"seed carved room");
        Chunk_Manager world(1,false);world.set_world_generator(g);world.set_world_storage(f,g->get_storage_key());world.set_vertical_radius(1);
        const glm::vec3 p{key.x*32+16.5f,float(y)+.02f,key.y*32+16.5f};
        for(int n=0;n<1500&&!world.is_chunk_loaded(key.x,cy,key.y);++n){
            world.update_player_position(p.x,p.y,p.z);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        ck(world.is_chunk_loaded(key.x,cy,key.y),"resident fixture");
        const auto v=glm::ivec3(glm::floor(p));
        ck(world.get_block_world(v.x,v.y-1,v.z)==(lit?B::Glowstone:B::Stone)&&
           world.get_block_world(v.x,v.y,v.z)==(flooded?B::Water:B::Air),"room cells");
        ck((world.get_packed_light_world(v.x,v.y,v.z)>>4)==0,"enclosed room");
        if(lit){
            for(int n=0;n<500&&(world.get_packed_light_world(v.x,v.y,v.z)&15u)<=7u;++n){
                world.update_player_position(p.x,p.y,p.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            ck((world.get_packed_light_world(v.x,v.y,v.z)&15u)>7u,"real block light above hostile threshold");
        }
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        Mob_Player_View player;player.position=p;player.alive=true;player.survival=false;player.overworld=true;
        player.spawn_radius=16;player.night=false;player.sky_brightness=1.f;player.night_light_floor=15;
        unsigned seen=0;
        for(int tick=1;tick<=500;++tick){
            (void)mobs.update_tick(.05f,player,world,drops);
            if(tick%100)continue;
            std::stringstream ss;mobs.save_wild(ss);W::Store store;store.load(ss);
            unsigned count=0;
            store.each([&](const W::Record& r){
                if(r.group!=W::Group::Hostile||r.kind!=unsigned(Hostile_Kind::Slime))return;
                const auto q=glm::ivec3(glm::floor(r.position));if(Slime_Habitat::column(q.x)!=key.x||Slime_Habitat::column(q.z)!=key.y)return;
                if(q.y<y||q.y>=y+6)return;
                ++count;
                ck(r.tier<=2&&Slime_Habitat::cave_site(seed,q.x,q.y,q.z,0),"spawn in eligible room");
                ck(glm::distance(p,r.position)>4.f,"not on player");
            });
            seen=std::max(seen,count);
            if(want&&seen)break;
        }
        ck(bool(seen)==want,"cave spawn eligibility");
        ck(seen<=2,"local cap");
        mobs.shutdown();
        std::cout<<label<<": "<<seen<<" slime(s), column "<<key.x<<","<<key.y<<", feet Y "<<y<<"\n";
    };
    lane("selected",yes,16,false,true);
    lane("lit-selected",yes,16,false,true,true);
    lane("other-column",no,16,false,false);
    lane("high",yes,48,false,false);
    lane("flooded",yes,16,true,false);
    std::cout<<"PASS natural cave owner, seed-stable selected column, high and flooded refusal.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
