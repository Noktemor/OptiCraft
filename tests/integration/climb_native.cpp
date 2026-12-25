#include "entities/player/Climb_Rules.h"
#include "world/blocks/Block_Shapes.h"
#include "entities/player/Player.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <filesystem>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>
namespace fs=std::filesystem;using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"fresh fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    const B ladder=B(411);ck(get_block_props(ladder).shape==Block_Shape::Ladder,"actual ladder");
    for(unsigned f=0;f<4;++f){
        const Climb_Rules::Contact c{true,true,uint8_t(f)};auto wall=Climb_Rules::wall(uint8_t(f));
        Shape_Box b[16];ck(shape_boxes(Block_Shape::Ladder,uint8_t(f),b)==1,"ladder panel");
        const int axis=wall.x!=0?0:2;
        ck(wall[axis]>0?b[0].hi[axis]==1.f&&b[0].lo[axis]==15.f/16.f:b[0].lo[axis]==0.f&&b[0].hi[axis]==1.f/16.f,"visual/raycast panel touches actual support");
        ck(Climb_Rules::vertical(c,-20.f,wall,false,false)==Climb_Rules::climb_speed,"four wall directions");
        ck(Climb_Rules::vertical(c,-20.f,-wall,false,false)==-Climb_Rules::descent_limit,"away capped descent");
    }
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File f(path/"world.json");ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);
    g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_vertical_radius(2);
    auto c=w.get_chunk_coords_for_world(8,240,8);auto end=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident world");
    auto set=[&](V q,B b,uint8_t m=0){if(w.get_block_world(q.x,q.y,q.z)!=b||w.get_block_meta_world(q.x,q.y,q.z)!=m)ck(w.set_block_world(q.x,q.y,q.z,b,m),"set");};
    for(int x=6;x<15;++x)for(int z=6;z<11;++z)set({x,239,z},B::Stone);
    for(int y=240;y<=247;++y){set({8,y,7},B::Stone);set({8,y,8},ladder);set({12,y,8},B::Cave_Vine);}
    auto step=[&](Player& p,int n,float forward,bool jump,bool crouch){
        for(int i=0;i<n;++i){p.set_movement_input({forward,0,jump,crouch},{0,0,-1},{1,0,0});p.update(1.f/60.f,w);}
    };
    Player p;p.set_position({8.5f,240.01f,8.5f});p.set_fall_damage_enabled(true);
    step(p,60,1,false,false);const float up=p.get_position().y;
    ck(up>243.f&&up<244.2f,"real ladder climb toward wall");
    step(p,60,0,false,true);const float held=p.get_position().y;ck(std::abs(held-up)<.03f,"sneak holds ladder");
    step(p,60,0,false,false);const float down=p.get_position().y;ck(down<held-2.5f&&down>=held-3.05f,"controlled descent");
    step(p,60,0,true,false);ck(p.get_position().y>down+3.f,"jump climbs");
    Player vine;vine.set_position({12.5f,240.05f,8.5f});step(vine,60,0,true,false);ck(vine.get_position().y>243.f,"hanging vine climb");
    const float v=vine.get_position().y;step(vine,60,0,false,true);ck(std::abs(vine.get_position().y-v)<.03f,"hanging vine hold");
    Player caught;caught.set_fall_damage_enabled(true);caught.set_position({8.5f,250.5f,8.5f});const auto hp=caught.get_health();
    for(int i=0;i<600&&!caught.is_on_ground();++i)step(caught,1,0,false,false);
    ck(caught.is_on_ground()&&caught.get_health()==hp,"grab ladder during fall without injury");
    // Authoritative placement, not merely ray input, verifies all four supports.
    for(uint8_t f=0;f<4;++f){
        V pos{16+int(f)*3,240,20};const V wall=pos+Ladder_Mount::offset(f);
        set(pos,B::Air);set(wall,B::Air);
        ck(!w.place_player_block_world(pos,ladder,f),"no unsupported placement");
        set(wall,B::Stone_Slab);ck(!w.place_player_block_world(pos,ladder,f),"partial wall rejected");
        set(wall,B::Stone);ck(w.place_player_block_world(pos,ladder,f),"supported orientation");
        set(wall,B::Air);
    }
    ck(Ladder_Mount::state({0,0,0},0,[](V)->std::optional<B>{return {};})==Ladder_Mount::State::Unknown,"unknown wall is not air");
    const auto wall_vine=Wall_Vine::block;
    ck(get_block_props(wall_vine).shape==Block_Shape::Ladder&&!get_block_props(wall_vine).is_solid,"wall vine registry");
    using State=Ladder_Mount::State;
    const V tip{5,248,12};
    auto no_wall=[](V)->std::optional<B>{return B::Air;};
    ck(Ladder_Mount::state(tip,0,no_wall,wall_vine)==State::Missing,"both supports absent");
    ck(Ladder_Mount::state(tip,0,[&](V q)->std::optional<B>{if(q.y>tip.y)return {};return B::Air;},wall_vine)==State::Unknown,"unknown upper section");
    ck(Ladder_Mount::state(tip,0,[&](V q)->std::optional<B>{if(q.y>tip.y)return wall_vine;return {};},wall_vine)==State::Supported,"upper vine when wall unknown");
    ck(Ladder_Mount::state(tip,0,[&](V q)->std::optional<B>{return q.y>tip.y?wall_vine:B::Air;},ladder)==State::Missing,"ladder cannot hang");
    ck(!w.place_player_block_world(tip,wall_vine,0),"unsupported wall vine placement");
    set(tip+V(0,0,-1),B::Jungle_Log);
    ck(w.place_player_block_world(tip,wall_vine,0),"wall attached vine placement");
    for(int i=1;i<=7;++i)ck(w.place_player_block_world(tip-V(0,i,0),wall_vine,0),"hanging chain");
    set({5,240,12},B::Stone);
    Player wall_climber;wall_climber.set_position({5.5f,241.01f,12.5f});
    step(wall_climber,60,0,true,false);
    ck(wall_climber.get_position().y>244.f,"physical climb of hanging thin vine");
    std::cout<<"PASS wall vine placement, pending support, seven hanging cells, real player climbs."<<'\n';
    Player unsupported;unsupported.set_position({16.5f,240.01f,20.5f});
    set({16,239,20},B::Stone);step(unsupported,60,0,true,false);
    ck(unsupported.get_position().y<242.f,"unsupported ladder cannot climb");
    std::cout<<"PASS upward "<<up-240.01f<<"/s hold drift "<<held-up<<" descent "<<held-down<<"/s, jump, vine and safe landing HP "<<hp<<"\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
