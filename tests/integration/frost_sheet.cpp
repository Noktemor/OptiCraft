// Run against the production Chunk_Manager via tools/link_mesh_fixture.py.
#include "world/chunks/Chunk_Manager.h"
#include "world/fluids/Frost_Step.h"
#include "world/blocks/Block_Shapes.h"
#include "world/enchanting/Silk_Mining.h"
#include "world/storage/World_File.h"
#include "world/logic/Logic_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using V=glm::ivec3;
void ck(bool v,const char* s){if(!v)throw std::runtime_error(s);}
constexpr V up(0,1,0);
B type(Chunk_Manager& w,V p){return w.get_block_world(p.x,p.y,p.z);}
uint8_t meta(Chunk_Manager& w,V p){return w.get_block_meta_world(p.x,p.y,p.z);}
void put(Chunk_Manager& w,V p,B b,uint8_t m=0){if(type(w,p)!=b||meta(w,p)!=m)ck(w.set_block_world(p.x,p.y,p.z,b,m),"setup write");}
constexpr V front(31,95,11),rear(32,95,11),slope(31,95,15),plant(32,95,15),shape(31,95,18),roof(32,95,18),lava(31,95,21);
void well(Chunk_Manager& w,V p){put(w,p-up,B::Stone);for(V d:{V(1,0,0),V(0,0,1),V(-1,0,0),V(0,0,-1)})put(w,p+d,B::Stone);put(w,p+up,B::Air);}
int main(int argc,char** argv)try {
    ck(argc==2,"fresh fixture directory");
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    const auto dir=std::filesystem::path(argv[1]);ck(std::filesystem::create_directory(dir),"fresh fixture required");
    World_File file(dir/"world.json");World_Settings ws;ws.seed=41873;ws.generation_algorithm=9;
    ck(file.save(ws),"write test metadata");
    auto gen=std::make_shared<World_Generator>("Classic",ws.seed,Dimension_Id::Superflat);gen->set_generation_algorithm(9);
    const auto& props=get_block_props(B::Frost_Sheet);
    ck(props.unbreakable()&&props.is_solid&&props.drop_id==0&&!props.show_in_creative,"registry: immovable existing piston rule, no item drop");
    for(bool reopen:{false,true}){
        Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
        auto advance=[&]{w.update_player_position(31.5,96.0,11.5);};
        auto loaded=[&](V pos){const auto c=w.get_chunk_coords_for_world(pos.x,pos.y,pos.z);return w.is_chunk_loaded(c.x,c.y,c.z);};
        for(int i=0;i<2000&&(!loaded(front)||!loaded(rear)||!loaded(front+up)||!loaded(rear+up));++i){advance();std::this_thread::sleep_for(std::chrono::milliseconds(4));}
        ck(loaded(front)&&loaded(rear)&&loaded(front+up)&&loaded(rear+up),"resident X/Y seams");
        if(!reopen){
            // Shared edge across the chunk seam: support and banks are guarded
            // so dropped sources cannot mask the exact 1 -> 0 metadata restore.
            for(auto p:{front,rear,slope,plant,shape,roof,lava})well(w,p);
            put(w,front,B::Water);put(w,rear,B::Water);
            put(w,slope,B::Water,4);put(w,plant,B::Sea_Grass,0);
            const uint8_t slab=Half_Block::upper_bit|Waterlogged::bit;put(w,shape,B::Oak_Slab,slab);
            put(w,roof,B::Water);put(w,roof+up,B::Stone);
            put(w,lava,B::Lava);
            ck(w.freeze_surface_source(front)&&w.freeze_surface_source(rear),"only regular source freezes");
            ck(type(w,front)==B::Frost_Sheet&&meta(w,front)==Frost_Step::marker,"sheet metadata");
            ck(!w.freeze_surface_source(slope)&&meta(w,slope)==4,"retain exact flowing level");
            ck(!w.freeze_surface_source(plant)&&type(w,plant)==B::Sea_Grass,"retain plant");
            ck(!w.freeze_surface_source(shape)&&meta(w,shape)==slab,"retain waterlogging and upper slab");
            ck(!w.freeze_surface_source(roof)&&type(w,roof)==B::Water,"no freeze under ceiling");
            ck(!w.freeze_surface_source(lava)&&type(w,lava)==B::Lava,"no lava freeze");
            ck(!w.freeze_surface_source({100000,95,100000}),"never generate a missing source");
            // Tick the real copper implementation, unchanged from stage 87.
            // An ordinary powered piston pushes stone; the same signal and
            // orientation cannot move the protected temporary ice.
            const V east(1,0,0),base=front-east,control(25,95,22);
            Logic_Manager logic;
            for(auto p:{base,control}){
                put(w,p,B::Piston,1);put(w,p+up,B::Lever_On);
                logic.track(p);logic.track(p+up);
            }
            put(w,control+east,B::Stone);put(w,control+east*2,B::Air);
            auto world=make_chunk_world(w);
            for(int i=0;i<8;++i)logic.step(world);
            ck(type(w,control+east)==B::Piston_Head&&type(w,control+east*2)==B::Stone,"control piston pushes stone");
            ck(type(w,front)==B::Frost_Sheet&&type(w,base)==B::Piston,"powered piston cannot transport frost");

            for(int i=0;i<40;++i)w.update_fluids(.05f);
            ck(type(w,front)==B::Frost_Sheet,"ordinary water ticks cannot thaw early");
            ck(w.save_all(),"save real chunks while frozen");
        }else{
            ck(type(w,front)==B::Frost_Sheet&&type(w,rear)==B::Frost_Sheet,"read actual frost IDs before ticking");
            ck(meta(w,front)==Frost_Step::marker&&meta(w,rear)==Frost_Step::marker,"read sparse marker before ticking");
            for(int i=0;i<100;++i){advance();w.update_fluids(.05f);}
            ck(type(w,front)==B::Water&&meta(w,front)==0&&type(w,rear)==B::Water&&meta(w,rear)==0,"melt restores actual sources across reload");
            ck(type(w,plant)==B::Sea_Grass&&meta(w,shape)==(Half_Block::upper_bit|Waterlogged::bit),"unrelated fluid metadata");
        }
    }
    std::cout<<"PASS: Frost source, metadata and thaw on resident and reopened real V9 chunks; no mining/drop, roof/flow/plant/slab/lava protected.\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
