// Real saved-world fixture + simulation-owner roof queries. Link against the
// OptiCraft game objects instead of main, run from the repository root.
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <cmath>
#include <thread>
using B=Block_Types;
constexpr B glass=static_cast<B>(260);

static void scenic(Chunk_Block_Grid& b,int cx,int cz){
    auto ground=[](int x,int z){
        const int trail=44+int(2.8*std::sin(z*.19));
        const float ridge=std::max(0.f,14.f-std::hypot(float(x)-55.f,(float(z)+7.f)*1.12f));
        const float bank=std::max(0.f,8.f-std::hypot(float(x)-63.f,(float(z)-17.f)*.43f));
        return 7+int(ridge+std::max(0.f,bank-1.f)+((std::abs(x-trail)>4)?1.3*std::sin(x*.37+z*.13):0.0));
    };
    auto set=[&](int x,int y,int z,B block){
        if(x>=cx*32&&x<(cx+1)*32&&z>=cz*32&&z<(cz+1)*32&&y>=0&&y<32)
            b.set(x-cx*32,y,z-cz*32,block);
    };
    for(int x=std::max(32,cx*32);x<(cx+1)*32;++x)for(int z=cz*32;z<(cz+1)*32;++z){
        const int y=ground(x,z),trail=44+int(2.8*std::sin(z*.19));
        for(int h=7;h<=y;++h)set(x,h,z,h==y?B::Grass:B::Stone);
        if(std::abs(x-trail)<=2)set(x,y,z,(x+z)%4==0?B::Cobblestone:B::Gravel);
        else if((9*x+7*z)%17==0)set(x,y+1,z,B::Fern);
    }
    // Moss and dark spruce break up the rainy silhouette beyond the trail.
    for(const auto p:std::array<glm::ivec2,15>{{{34,6},{34,12},{35,26},{39,18},{39,29},{38,0},{50,5},{52,11},
           {52,21},{55,28},{57,16},{57,7},{61,9},{60,30},{61,-4}}}){
        const int y=ground(p.x,p.y),h=5+(p.x+p.y)%4;
        for(int j=1;j<=h;++j)set(p.x,y+j,p.y,B::Spruce_Log);
        for(int j=2;j<=h+1;++j){
            const int r=j==h+1?0:j==h?1:j%2==0?2:1;
            for(int ox=-r;ox<=r;++ox)for(int oz=-r;oz<=r;++oz)
                if(std::abs(ox)+std::abs(oz)<=r+1&&(ox||oz||j>h))
                    set(p.x+ox,y+j,p.y+oz,B::Spruce_Leaves);
        }
    }
    // A small original lantern shelter gives the falling streaks dark and
    // bright backdrops at the same depth, without changing runtime assets.
    for(int x=36;x<=41;++x)for(int z=8;z<=14;++z){
        set(x,8,z,B::Mossy_Stone);
        const bool corner=(x==36||x==41)&&(z==8||z==14);
        for(int y=9;y<=12;++y){
            if(corner)set(x,y,z,B::Spruce_Log);
            else if(x==36||z==8)set(x,y,z,B::Spruce_Planks);
            else set(x,y,z,B::Air);
        }
        set(x,13,z,B::Spruce_Planks);
    }
    for(int x=37;x<=40;++x)for(int z=9;z<=13;++z)set(x,14,z,B::Spruce_Planks);
    set(37,9,13,B::Torch);set(40,9,9,B::Torch);
}

int main(int argc,char** argv){
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    const std::filesystem::path root=argv[1];
    std::filesystem::create_directories(root);
    const World_File world(root/"world.json");
    World_Settings st;st.name="Rain under cover";st.seed=31337;st.generation_algorithm=6;
    st.dimension="superflat";st.biome="Plains";st.game_mode="spectator";
    st.has_player_position=true;st.player_x=16.5f;st.player_y=8.2f;st.player_z=28.5f;
    assert(world.save(st));
    auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);
    gen->set_generation_algorithm(6);
    const auto storage=gen->get_storage_key();
    for(int cz=-1;cz<=1;++cz)for(int cx=-1;cx<=1;++cx){
        Chunk_Block_Grid b;
        for(int x=0;x<32;++x)for(int z=0;z<32;++z){
            const int xx=cx*32+x,zz=cz*32+z;
            for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
            b.set(x,7,z,xx>=14&&xx<=18?B::Gravel:B::Grass);
            if(xx>=2&&xx<=13&&zz>=4&&zz<=24){
                b.set(x,14,z,B::Stone);
                if(xx==2||xx==13||zz==4||zz==24)
                    for(int y=8;y<14;++y)b.set(x,y,z,B::Cobblestone);
            }
            if(xx>=20&&xx<=28&&zz>=4&&zz<=24)b.set(x,14,z,glass);
            if(xx==24&&zz==7)b.set(x,21,z,glass);
        }
        if(cx==1)scenic(b,cx,cz);
        assert(world.save_chunk(cx,0,cz,storage,b));
    }
    assert(world.flush_chunks(storage));
    Chunk_Manager w(1,false);
    w.set_world_generator(gen);w.set_world_storage(world,storage);w.set_vertical_radius(1);
    auto end=std::chrono::steady_clock::now()+std::chrono::seconds(25);
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<end){
        w.update_player_position(16.5f,9.f,20.f);
        std::this_thread::sleep_for(std::chrono::milliseconds(6));
    }
    assert(w.is_chunk_loaded(0,0,0));
    bool impact=false;
    assert(w.rain_visual_floor(16,20,3,21,&impact)==8&&impact);
    assert(w.rain_visual_floor(16,20,9,21,&impact)==9&&!impact);
    assert(w.rain_visual_floor(5,20,3,21)==15);
    assert(w.rain_visual_floor(23,20,3,21)==15);
    assert(!w.rain_visual_floor(24,7,3,21));
    assert(!w.rain_visual_floor(1000,1000,3,21));
    assert(w.set_block_world(16,14,20,glass));
    assert(w.rain_visual_floor(16,20,3,21)==15);
    assert(w.set_block_world(16,14,20,B::Air));
    assert(w.rain_visual_floor(16,20,3,21)==8);
    std::cout<<"PASS rain floors: exposed ground, solid/glass roof, high roof, unloaded area, roof edit and removal.\n";
}
