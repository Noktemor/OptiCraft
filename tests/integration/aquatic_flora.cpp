// Integration: real V9 world decoration, resident chunks, fluid ticks, player mouse actions, and disk reload.
// Build with tools/link_mesh_fixture.py; run with a fresh directory under an X11 display.
#include "glad/gl.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Player.h"
#include "input/Input_Manager.h"
#include "physics/Liquid_Physics.h"
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Block_Interaction.h"
#include "world/fluids/Liquid_Bucket.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>
#include <stdexcept>
using B=Block_Types;using V=glm::ivec3;constexpr V up{0,1,0};
void check(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}
B tile(Chunk_Manager& w,V p){return w.get_block_world(p.x,p.y,p.z);}
uint8_t state(Chunk_Manager& w,V p){return w.get_block_meta_world(p.x,p.y,p.z);}
void put(Chunk_Manager& w,V p,B b,uint8_t m=0){if(tile(w,p)!=b||state(w,p)!=m)check(w.set_block_world(p.x,p.y,p.z,b,m),"set fixture cell");}
void step(Chunk_Manager& w,int ticks){
    for(int i=0;i<ticks;++i){w.update_player_position(30.5f,96.5f,11.5f);w.update_fluids(.11f);}
}
void well(Chunk_Manager& w,V p){
    put(w,p-up,B::Stone);
    for(auto d:{V(1,0,0),V(-1,0,0),V(0,0,1),V(0,0,-1)}){
        put(w,p+d,B::Stone); put(w,p+up+d,B::Stone);
    }
}
static constexpr V row(int i){return V(22+3*i,95,11);}
int main(int argc,char** argv)try {
    check(argc>=2,"need fresh world directory");
    check(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    check(glfwInit(),"glfw");glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* win=glfwCreateWindow(64,64,"submerged flora",nullptr,nullptr);check(win,"window");
    const auto path=std::filesystem::path(argv[1]);std::filesystem::create_directories(path);
    World_File file(path/"world.json");World_Settings settings;settings.seed=31237;settings.generation_algorithm=9;
    check(file.save(settings),"world settings");
    auto gen=std::make_shared<World_Generator>("Classic",settings.seed,Dimension_Id::Superflat);gen->set_generation_algorithm(9);
    for(bool reopen:{false,true}){
        Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(1);
        auto loaded=[&](V p){auto c=w.get_chunk_coords_for_world(p.x,p.y,p.z);return w.is_chunk_loaded(c.x,c.y,c.z);};
        for(int i=0;i<1000&&(!loaded(row(0))||!loaded(row(6))||!loaded(row(6)+up));++i){w.update_player_position(30.5f,96.5f,11.5f);std::this_thread::sleep_for(std::chrono::milliseconds(7));}
        check(loaded(row(0))&&loaded(row(6))&&loaded(row(6)+up),"resident across X and Y chunk seams");
        Input_Manager input(win);Renderer renderer;Dropped_Item_Manager drops;Player player;
        player.set_position({22.5f,96.f,3.5f});
        Inventory bag;bag.set_mode(Game_Mode::Survival);auto* hand=bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
        auto click=[&](V p,B held,bool place){
            *hand={held,2};Block_Interaction interaction;interaction.set_place_block(held);
            int btn=place?GLFW_MOUSE_BUTTON_RIGHT:GLFW_MOUSE_BUTTON_LEFT;
            input.record_mouse_button_event(btn,GLFW_RELEASE);input.update();
            input.record_mouse_button_event(btn,GLFW_PRESS);input.update();
            check(input.latch_tick_input(true),"latch real input");input.begin_tick_input();
            interaction.update(1.f,glm::vec3(p)+glm::vec3(.5f,3.8f,.5f),glm::vec3(0,-1,0),input,player,w,renderer,bag,drops);
            input.record_mouse_button_event(btn,GLFW_RELEASE);input.update();
        };
        if(!reopen){
            for(int i=0;i<7;++i){
                const auto p=row(i);well(w,p);put(w,p,B::Water);
                click(p,B(182+i),true);check(tile(w,p)==B(182+i)&&hand->count==1,"plant via survival right click");
                put(w,p+up,B::Water);
            }
            // Original release classified all seven as replaceable XStyle flora;
            // a source directly above overwrote every one on the first downward tick.
            step(w,180);
            int surviving=0;for(int i=0;i<7;++i)surviving+=tile(w,row(i))==B(182+i);
            std::cout<<"Survived seven sources after ticking: "<<surviving<<"/7"<<std::endl;
            check(surviving==7,"water destroyed marine flora");
            click(row(0),B::Bone_Meal,true);check(tile(w,row(0)+up)==B::Kelp&&hand->count==1,"bonemeal through chunk seam");
            click(row(0)+up,B::Bone_Meal,true);check(tile(w,row(0)+up*2)==B::Air&&hand->count==2,"no growth into air or item loss");
            auto sample=Liquid_Physics::sample(w,glm::vec3(row(0))+glm::vec3(.5f,.02f,.5f),1.8f);
            check(sample.head_resident&&sample.body_in_liquid&&sample.head_in_liquid,"body/head in two kelp cells");
            Liquid_Physics::Breath breath;breath.air=5;breath.tick(1,sample.head_in_liquid,15);check(breath.air==4,"breath ticks down");
            for(int i=1;i<7;++i)check(Liquid_Physics::point_in_water(w,glm::vec3(row(i))+.5f),"underwater camera inside flora");
            const V flow{29,98,19};well(w,flow);put(w,flow,B::Water,4);click(flow,B::Sea_Grass,true);
            check(tile(w,flow)==B::Sea_Grass&&state(w,flow)==4,"side current carried over on planting");
            check(!Liquid_Bucket::collect(tile(w,flow),state(w,flow)),"current not a source bucket");
            click(flow,B::Air,false);check(tile(w,flow)==B::Water&&state(w,flow)==4,"breaking retains side current");
            put(w,flow+up,B::Water);put(w,flow,B::Water,8);click(flow,B::Coral_Fan,true);
            step(w,80);check(tile(w,flow)==B::Coral_Fan&&state(w,flow)==8,"falling plant not a source");
            put(w,flow+up,B::Air);step(w,80);check(tile(w,flow)==B::Air,"unfed flow drains; no self sustained source");
            click(flow,B::Kelp,true);check(tile(w,flow)==B::Air&&hand->count==2,"no water created on land");
            put(w,flow,B::Tall_Grass);put(w,flow+up,B::Water);step(w,80);check(tile(w,flow)==B::Water,"normal terrestrial grass still flushes");
            // Preserve an exact nonzero flow level on disk, without ticking between setup and checkpoint.
            put(w,flow,B::Water,6);click(flow,B::Sea_Anemone,true);
            check(tile(w,flow)==B::Sea_Anemone&&state(w,flow)==6,"set persistence flow");
            check(w.save_all(),"save");
        }else{
            for(int i=0;i<7;++i)check(tile(w,row(i))==B(182+i)&&state(w,row(i))==0,"reload natural/source state");
            const V flow{29,98,19};check(tile(w,flow)==B::Sea_Anemone&&state(w,flow)==6,"reload exact flow metadata");
            click(row(1),B::Air,false);check(tile(w,row(1))==B::Water&&state(w,row(1))==0,"breaking returns source");
            auto q=row(4);auto plan=Liquid_Bucket::collect(tile(w,q),state(w,q));check(plan&&plan->cell==B::Air&&plan->result==B::Water_Bucket,"bucket drains obligate coral");
            put(w,q,plan->cell,plan->meta);
            put(w,row(6)+up,B::Sponge);step(w,100);check(tile(w,row(6))==B::Air&&tile(w,row(6)+up)==B::Wet_Sponge,"sponge takes water and obligate anemone");
        }
    }
    // Exercise the real V9 decorator and the loaded-chunk fluid scheduler in
    // an unedited ocean. Search deterministically; keep user saves untouched.
    auto ocean=std::make_shared<World_Generator>("Classic",settings.seed,Dimension_Id::Overworld);
    ocean->set_generation_algorithm(9);
    V anchor{};B species=B::Air;
    for(int i=0;i<512&&species==B::Air;++i){
        const int cx=(i*61)%211-105,cz=(i*97)%223-111;
        const int h=ocean->get_height(cx*32+16,cz*32+16);
        if(h<34||h>59)continue;
        Chunk chunk(cx,1,cz,*ocean);chunk.generate_blocks();
        for(int y=1;y<30&&species==B::Air;++y)for(int z=1;z<31&&species==B::Air;++z)for(int x=1;x<31;++x){
            const auto b=chunk.get_block(x,y,z);
            if(Waterlogged::aquatic(b)){species=b;anchor=V(cx*32+x,32+y,cz*32+z);break;}
        }
    }
    check(species!=B::Air,"natural V9 ocean flora not found");
    {
        Chunk_Manager oceanWorld(1,false);oceanWorld.set_world_generator(ocean);oceanWorld.set_vertical_radius(1);
        const auto c=oceanWorld.get_chunk_coords_for_world(anchor.x,anchor.y,anchor.z);
        for(int i=0;i<1200&&!oceanWorld.is_chunk_loaded(c.x,c.y,c.z);++i){
            oceanWorld.update_player_position(anchor.x+.5f,anchor.y+.5f,anchor.z+.5f);
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
        check(oceanWorld.is_chunk_loaded(c.x,c.y,c.z)&&tile(oceanWorld,anchor)==species,"natural plant did not arrive");
        for(int i=0;i<180;++i){
            oceanWorld.update_player_position(anchor.x+.5f,anchor.y+.5f,anchor.z+.5f);
            oceanWorld.update_fluids(.11f);
        }
        check(tile(oceanWorld,anchor)==species&&Liquid_Physics::point_in_water(oceanWorld,glm::vec3(anchor)+.5f),"natural plant lost or dry");
        std::cout<<"PASS untouched V9: "<<get_block_props(species).name<<" at "<<anchor.x<<","<<anchor.y<<","<<anchor.z<<" remained submerged"<<std::endl;
    }
    glfwDestroyWindow(win);glfwTerminate();
    std::cout<<"PASS survival placement/mining, breath, current, waterfall, drying, independent chunks, sponge and save/reopen"<<std::endl;
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
