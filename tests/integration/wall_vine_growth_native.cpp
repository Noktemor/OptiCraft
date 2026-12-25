#include "world/crafting/Vine_Growth.h"
#include "world/crafting/Crop_Manager.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
namespace fs=std::filesystem;using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;
static void ck(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto vine=Wall_Vine::block;const V zero(0),up(0,1,0);
    auto meta=[](V){return uint8_t(1);};
    auto mock=[&](int length,bool anchor,bool unknown,bool blocked){
        return Vine_Growth::downward(zero,[&](V p)->std::optional<B>{
            if(p.y==-1&&p.x==0)return blocked?B::Stone:B::Air;
            if(p.x==0&&p.y>=0&&p.y<length)return vine;
            if(p.x==1&&p.y==length-1)return anchor?B::Jungle_Log:B::Air;
            if(p.x==0&&p.y==length&&unknown)return {};
            return B::Air;
        },meta);
    };
    ck(mock(1,true,false,false)==1,"one anchored vine");
    ck(mock(11,true,false,false)==1,"11 can become 12");
    ck(!mock(12,true,false,false),"cap");
    ck(!mock(3,false,false,false),"no root");
    ck(!mock(3,true,true,false),"unknown upward chain");
    ck(!mock(3,true,false,true),"blocked target");
    const auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"fresh fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    auto c=w.get_chunk_coords_for_world(8,240,8);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident");
    const V anchor(8,252,8);
    ck(w.set_block_world(anchor.x+1,anchor.y,anchor.z,B::Jungle_Log),"wall");
    ck(w.place_player_block_world(anchor,vine,1),"plant");
    Crop_Manager crops;
    auto count=[&]{
        int len=0;
        for(int i=0;i<16;++i){
            auto p=anchor-i*up;
            if(w.get_block_world(p.x,p.y,p.z)!=vine)break;
            ck(w.get_block_meta_world(p.x,p.y,p.z)==1,"inherited facing");
            ++len;
        }
        return len;
    };
    int scans=0;
    for(;scans<30000&&count()<12;++scans)crops.discover_stack_plants(.25f,w,V(8,240,8));
    ck(count()==12,"real resident bounded scheduler grew to 12");
    for(int i=0;i<2000;++i)crops.discover_stack_plants(.25f,w,V(8,240,8));
    ck(count()==12,"no 13th growth");
    ck(w.save_all(),"save");
    std::cout<<"PASS six growth cases and actual Crop_Manager grew one wall vine to 12 after "<<scans<<" bounded discovery calls, no further growth.\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
