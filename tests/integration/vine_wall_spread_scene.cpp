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
using B=Block_Types;using V=glm::ivec3;namespace fs=std::filesystem;
static constexpr V root_vine{8,10,8},player{16,7,14};
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void mocks(){
    for(uint8_t facing=0;facing<4;++facing){
        const V wall=Ladder_Mount::offset(facing),tangent(wall.z,0,-wall.x),p(0);
        const auto meta=[&](V){return facing;};
        for(unsigned dir=0;dir<3;++dir){
            const V target=p+(dir==0?V(0,1,0):dir==1?tangent:-tangent);
            const auto read=[&](V q)->std::optional<B>{if(q==p)return Wall_Vine::block;if(q==p+wall||q==target+wall)return B::Stone;return B::Air;};
            auto plan=Vine_Growth::wall_target(p,dir,read,meta);ck(plan&&plan->cell==target&&plan->facing==facing,"all facing/direction combinations");
            ck(!Vine_Growth::wall_target(p,dir,[&](V q)->std::optional<B>{if(q==target)return B::Stone;return read(q);},meta),"blocked target");
            ck(!Vine_Growth::wall_target(p,dir,[&](V q)->std::optional<B>{if(q==target+wall)return {};return read(q);},meta),"unknown wall");
            ck(!Vine_Growth::wall_target(p,dir,[&](V q)->std::optional<B>{if(q==p+wall)return B::Air;return read(q);},meta),"hanging has no direct wall");
        }
    }
    auto sparse=[](V q)->std::optional<B>{return q.y==0&&q.z==0&&q.x>=-2&&q.x<2?Wall_Vine::block:B::Air;};
    auto dense=[](V q)->std::optional<B>{return q.y==0&&q.z==0&&q.x>=-2&&q.x<=2?Wall_Vine::block:B::Air;};
    ck(Vine_Growth::sparse_neighborhood(V(0),sparse),"four local vines can spread");
    ck(!Vine_Growth::sparse_neighborhood(V(0),dense),"five local vines block growth");
    ck(!Vine_Growth::sparse_neighborhood(V(0),[](V q)->std::optional<B>{if(q==V(-4,-1,-4))return {};return B::Air;}),"unknown density cell");
    std::cout<<"PASS 48 facing/support cases and 3 density cases\n";
}
static unsigned count(const Chunk_Block_Grid& g){
    unsigned n=0;
    for(int y=7;y<16;++y)for(int x=5;x<=11;++x)for(int z=6;z<=10;++z)
        if(g.get(x,y,z)==Wall_Vine::block){ck(z==8&&((y==10&&x>=7&&x<=9)||(y==11&&x==8)),"only supported cells");ck(g.get_meta(x,y,z)==0,"same orientation");++n;}
    return n;
}
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");if(argc==1){mocks();return 0;}
    ck(argc==3,"arguments");std::string mode=argv[1];auto path=fs::path(argv[2]);World_File f(path/"world.json");
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    if(mode=="verify"){Chunk_Block_Grid g;ck(f.load_chunk(0,0,0,key,g),"saved section");ck(count(g)==4,"all 3 new wall cells");std::cout<<"PASS 4 supported vine cells, exact facing\n";return 0;}
    ck(mode=="seed"||mode=="native","mode");ck(fs::create_directories(path),"fresh");World_Settings s;s.name="Wall vine spread";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=14.5f;s.day_time=.25f;s.game_rules.random_tick_speed=4096;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"settings");
    Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)g.set(x,y,z,B::Stone);
    for(int x=7;x<=9;++x){g.set(x,10,7,B::Stone);g.set(x,9,8,B::Stone);}g.set(8,11,7,B::Stone);g.set(root_vine.x,root_vine.y,root_vine.z,Wall_Vine::block);g.set_meta(8,10,8,0);
    ck(f.save_chunk(0,0,0,key,g)&&f.flush_chunks(key),"wall");if(mode=="seed")return 0;
    mocks();Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    const auto* c=w.get_chunk(0,0,0);ck(c,"resident");Crop_Manager crops;
    for(int i=0;i<1000;++i)crops.discover_stack_plants(.25f,w,player,0.f);
    ck(count(c->get_blocks())==1,"zero random ticks no spread");
    int scans=0;for(;scans<10000&&count(c->get_blocks())<4;++scans)crops.discover_stack_plants(.05f,w,player,100.f);
    ck(count(c->get_blocks())==4,"real scheduler spread left/right/up");
    for(int i=0;i<2000;++i)crops.discover_stack_plants(.05f,w,player,100.f);
    ck(count(c->get_blocks())==4,"no unsupported extras");ck(w.save_all(),"save");
    std::cout<<"PASS real bounded scheduler in "<<scans<<" calls, no extra cells\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
