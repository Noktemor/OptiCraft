#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "physics/Shallow_Contact.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Owned_Animal_Save.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <thread>
#include <chrono>
#include <stdexcept>
#include <cmath>
using B=Block_Types;using K=Aquatic::Kind;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void feet(float y,float expected,const char* name){std::cout<<name<<" feet "<<y<<'\n';ck(std::abs(y-expected)<.025f,name);}
static Pet_Save::Record pet(K kind,V p,const char* name,bool sit=true){
    Pet_Save::Record r;r.kind=kind;r.position=p;r.health=Aquatic::get(kind).hp;r.custom_name=name;r.state.tamed=true;r.state.sitting=sit;return r;
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);World_File file(root/"world.json");const std::string mode=argv[1];
    if(mode=="verify"){
        std::ifstream in(root/"pets.txt");unsigned n=0;
        ck(Owned_Animal_Save::read_all(in,[&](const Pet_Save::Record&r){
            if(r.custom_name=="Dust dog"||r.custom_name=="Half cat"||r.custom_name=="Thick wolf"){
                ++n;feet(r.position.y,r.custom_name=="Dust dog"?705.f:r.custom_name=="Half cat"?705.501f:705.876f,r.custom_name.c_str());ck(r.state.sitting&&r.health>0,"pet persisted");}
        },[](auto const&){}),"pet save");ck(n==3,"three named pets");
        std::cout<<"PASS three snow support pets persisted.\n";return 0;
    }
    ck(std::filesystem::create_directories(root),"fresh");
    World_Settings s;s.name="Snow on pet paws";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=22.5f;s.player_y=709;s.player_z=10.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(s),"world");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z){grid.set(x,0,z,B::Stone);if(x>=8){grid.set(x,1,z,Snow_Layers::block);grid.set_meta(x,1,z,x<16?0:x<24?3:6);}}
    ck(file.save_chunk(0,22,0,key,grid)&&file.flush_chunks(key),"floor");
    {std::ofstream out(root/"pets.txt");out<<Pet_Save::magic<<'\n';for(auto r:{pet(K::Dog,{12.5f,705,13.5f},"Dust dog"),pet(K::Cat,{20.5f,705,13.5f},"Half cat"),pet(K::Wolf,{28.5f,705,13.5f},"Thick wolf")})Pet_Save::write(out,r);ck(bool(out),"pets");}
    if(mode=="native"){
        Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(file,key);w.set_vertical_radius(1);
        for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(16,705,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
        ck(w.is_chunk_loaded(0,22,0),"resident");
        auto read=[](int x,int y,int)->std::optional<float>{if(x<0||x>31)return {};return y==705?x>=24?.875f:x>=16?.5f:0.f:0.f;};
        for(auto [x,h]:{std::pair{12.5f,705.f},std::pair{20.5f,705.501f},std::pair{28.5f,705.876f}})
            feet(Shallow_Contact::snow_walk_pose({x,705,12.5f},{x,705,12.5f},.2f,read).y,h,"pure depth");
        feet(Shallow_Contact::snow_walk_pose({28.5f,705.876f,13.5f},{20.5f,705.876f,13.5f},.2f,read).y,705.501f,"pure high to middle");
        feet(Shallow_Contact::snow_walk_pose({20.5f,705.501f,13.5f},{12.5f,705.501f,13.5f},.2f,read).y,705.f,"pure middle to bare");
        feet(Shallow_Contact::snow_walk_pose({20.5f,705.501f,13.5f},{20.5f,705.501f,13.5f},.2f,[](int,int,int)->std::optional<float>{return 0.f;}).y,705.f,"melted");
        Mobs_Update mobs;Dropped_Item_Manager drops;auto r=pet(K::Wolf,{28.5f,705.876f,15.5f},"Crossing",false);
        std::stringstream input;input<<Pet_Save::magic<<'\n';Pet_Save::write(input,r);ck(mobs.load_pets(input),"reopen high snow");
        Mob_Player_View view;view.position={20.5f,705,15.5f};view.overworld=false;view.survival=false;view.natural_spawning=false;
        bool half=false,bare=false;float min_x=28.5f;
        for(int i=0;i<300;++i){
            mobs.update_tick(.05f,view,w,drops);
            std::stringstream saved;mobs.save_pets(saved);std::optional<V> pos;
            ck(Owned_Animal_Save::read_all(saved,[&](const auto&p){if(p.custom_name=="Crossing")pos=p.position;},[](const auto&){}),"saved wolf");ck(pos.has_value(),"owner");
            min_x=std::min(min_x,pos->x);
            if(pos->x>17&&pos->x<23&&std::abs(pos->y-705.501f)<.025f){half=true;view.position={10.5f,705,15.5f};}
            if(pos->x>9&&pos->x<15&&std::abs(pos->y-705.f)<.025f)bare=true;
            if(half&&bare)break;
        }
        std::cout<<"actual moving wolf minimum x "<<min_x<<" half="<<half<<" bare="<<bare<<'\n';ck(half&&bare,"wolf transitions thick to half to dust");
        view.position={20.5f,705,15.5f};bool uphill_half=false,uphill_thick=false;
        for(int i=0;i<300;++i){
            mobs.update_tick(.05f,view,w,drops);
            std::stringstream saved;mobs.save_pets(saved);std::optional<V> pos;
            ck(Owned_Animal_Save::read_all(saved,[&](const auto&p){if(p.custom_name=="Crossing")pos=p.position;},[](const auto&){}),"saved wolf");ck(pos.has_value(),"owner");
            if(pos->x>17&&pos->x<23&&std::abs(pos->y-705.501f)<.025f){uphill_half=true;view.position={29.5f,705,15.5f};}
            if(pos->x>25&&pos->x<31&&std::abs(pos->y-705.876f)<.025f)uphill_thick=true;
            if(uphill_half&&uphill_thick)break;
        }
        std::cout<<"actual uphill half="<<uphill_half<<" thick="<<uphill_thick<<'\n';ck(uphill_half&&uphill_thick,"wolf transitions dust to half to thick");
        std::cout<<"PASS native real ownership and snow walking.\n";
    }
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
