#include "entities/player/Climb_Rules.h"
#include "world/blocks/Block_Shapes.h"
#include "entities/player/Player.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <chrono>
#include <thread>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr auto ladder=B(411),trapdoor=B(300);
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    ck(get_block_props(ladder).shape==Block_Shape::Ladder&&get_block_props(trapdoor).shape==Block_Shape::Trapdoor,"registry");
    for(uint8_t f=0;f<4;++f){
        V pos{0,1,0},below{0,0,0},wall=below+Ladder_Mount::offset(f);
        const uint8_t open=((4u-f)&3u)|4u;
        auto read=[&](V q)->std::optional<B>{if(q==below)return ladder;if(q==wall)return B::Stone;return B::Air;};
        auto meta=[&](V){return f;};
        auto state=[&](uint8_t m){return Climb_Rules::trapdoor_extension(trapdoor,pos,m,read,meta);};
        ck(state(open)==f&&state(open|8u)==f,"both open halves aligned");
        ck(!state(open&~4u)&&!state(uint8_t((open&~3u)|((open+1u)&3u))),"closed and misaligned");
        ck(!Climb_Rules::trapdoor_extension(trapdoor,pos,open,[&](V q)->std::optional<B>{if(q==wall)return {};return read(q);},meta),"unloaded wall");
        ck(!Climb_Rules::trapdoor_extension(trapdoor,pos,open,[&](V q)->std::optional<B>{if(q==below)return Wall_Vine::block;return read(q);},meta),"vine not ladder continuation");
        Shape_Box b[16];ck(shape_boxes(Block_Shape::Trapdoor,open,b)==1,"open panel");
        const auto direction=Ladder_Mount::offset(f);int axis=direction.x?0:2;
        ck(direction[axis]>0?b[0].hi[axis]==1.f:b[0].lo[axis]==0.f,"actual panel matches ladder side");
    }
    auto root=std::filesystem::absolute(argv[1]);ck(std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";World_File file(root/"world.json");ck(file.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(file,g->get_storage_key());w.set_vertical_radius(2);
    auto c=w.get_chunk_coords_for_world(16,240,16);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(16,240,16);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident");
    auto set=[&](V p,B b,uint8_t m=0){if(w.get_block_world(p.x,p.y,p.z)!=b||w.get_block_meta_world(p.x,p.y,p.z)!=m)ck(w.set_block_world(p.x,p.y,p.z,b,m),"fixture block");};
    for(uint8_t f=0;f<4;++f){
        V top{4+int(f)*6,244,12};auto direction=Ladder_Mount::offset(f);
        for(int i=1;i<=4;++i){const auto p=top-V(0,i,0);set(p+direction,B::Stone);set(p,ladder,f);}
        const uint8_t open=((4u-f)&3u)|4u;
        set(top,trapdoor,open);
        Player p;p.set_position(glm::vec3(top)+glm::vec3(.5f,.05f,.5f));
        auto forward=glm::vec3(direction),right=glm::vec3(-direction.z,0,direction.x);
        for(int i=0;i<10;++i){p.set_movement_input({1,0,false,false},forward,right);p.update(1.f/60.f,w);}
        const float dy=p.get_position().y-top.y-.05f;std::cout<<"facing "<<unsigned(f)<<" rise "<<dy<<'\n';
        ck(dy>.45f&&dy<.75f,"actual motion through top open trapdoor");
        set(top,trapdoor,open&~4u);
        Player closed;closed.set_position(glm::vec3(top)+glm::vec3(.5f,.4f,.5f));
        closed.set_movement_input({1,0,false,false},forward,right);closed.update(1.f/60.f,w);
        ck(closed.get_position().y<=float(top.y)+.401f,"closed hatch not climbable");
    }
    std::cout<<"PASS four actual ladder continuations and closed/mismatch/unknown/vine controls\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
