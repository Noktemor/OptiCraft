#include "world/blocks/Glazed_Tiles.h"
#include "world/blocks/Block_Interaction.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "commands/Copper_Block_State.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Player.h"
#include "input/Input_Manager.h"
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "rendering/vulkan/resources/VulkanBlockCatalog.h"
#include <glm/geometric.hpp>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <cmath>
namespace fs=std::filesystem;using B=Block_Types;using V=glm::ivec3;using namespace std::chrono_literals;
static void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
static glm::vec2 sample(glm::vec4 r,glm::vec2 p,bool q){
    if(q)p={p.y,1.f-p.x};
    return {r.x+(r.z-r.x)*p.x,r.y+(r.w-r.y)*p.y};
}
// Same unit-face coordinates consumed by the two actual vertex shaders,
// expressed in logical GL atlas coordinates (Vulkan flips atlas Y at upload).
static glm::vec2 gl_local(int f,glm::vec3 p){
    using namespace Block_Face;
    if(f==pos_x||f==neg_x)return {p.z,p.y};
    if(f==pos_y||f==neg_y)return {p.x,1.f-p.z};
    return {p.x,p.y};
}
static glm::vec2 vk_local(int f,glm::vec3 p){
    using namespace Block_Face;
    if(f==neg_x)return {p.z,p.y};
    if(f==pos_x)return {1.f-p.z,p.y};
    if(f==neg_y)return {p.x,p.z};
    if(f==pos_y)return {p.z,p.x};
    if(f==neg_z)return {1.f-p.x,p.y};
    return {p.x,p.y};
}
static bool same(glm::vec2 a,glm::vec2 b){return glm::length(a-b)<1e-6f;}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto path=fs::absolute(argv[1]);ck(!fs::exists(path)&&fs::create_directories(path),"fresh fixture");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    using namespace OptiCraft::Vulkan;
    const auto catalog=GpuBlockCatalog::build(Block_Registry::get_instance());
    const std::array<std::string_view,4> dirs{"north","east","south","west"};
    size_t checked=0;
    for(unsigned id=Glazed_Tiles::first;id<=Glazed_Tiles::last;++id){
        const B b=B(id);const auto& p=get_block_props(b);
        ck(p.orientation==Block_Orientation::Pattern&&p.uses_meta,"registered pattern orientation");
        const auto& desc=catalog.blocks[id];
        ck(desc.metaStride==6&&(desc.flags&VisualMeta)&&catalog.opaqueMesherFlags[id]==3,"actual opaque meta GPU catalog");
        std::array<glm::vec2,4> positions{};
        for(unsigned q=0;q<4;++q){
            const std::string command="minecraft:"+std::string(Glazed_Tiles::java_names[id-Glazed_Tiles::first])+"[facing="+std::string(dirs[q])+"]";
            const auto parsed=Copper_Block_State::parse(command,[](auto)->std::optional<B>{return {};});
            ck(parsed&&parsed->type==b&&parsed->meta==q&&parsed->mask==3,"Java command alias exact");
            for(unsigned f=0;f<6;++f){
                for(unsigned meta:{q,q|4u,q|128u,q|252u}){
                    bool gq=false;auto r=p.resolve_face_uv(f,uint8_t(meta),gq);
                    const auto& gpu=catalog.faces[desc.faceBase+meta*desc.metaStride+f];
                    auto vr=glm::vec4(gpu.uv[0],gpu.uv[1],gpu.uv[2],gpu.uv[3]);
                    for(const auto v:{glm::vec3(.17f,.31f,.67f),glm::vec3(.71f,.19f,.28f),glm::vec3(.36f,.82f,.43f)}){
                        const auto g=sample(r,gl_local(f,v),gq);
                        const auto k=sample(vr,vk_local(f,v),gpu.options[0]!=0);
                        ck(same(g,k),"exact GL/Vulkan rotated atlas coordinate on all faces");
                        auto expected=gl_local(f,v);
                        for(unsigned t=0;t<q;++t)expected={expected.y,1.f-expected.x};
                        ck(same(g,sample(p.textures.top,expected,false)),"true quarter-turn, not mirrored or collapsed");
                        ++checked;
                    }
                }
            }
            bool rot=false;auto rect=p.resolve_face_uv(Block_Face::pos_y,q,rot);
            positions[q]=sample(rect,{.17f,.31f},rot);
        }
        for(int a=0;a<4;++a)for(int b0=a+1;b0<4;++b0)ck(!same(positions[a],positions[b0]),"all four directions distinct");
        const auto bad=Copper_Block_State::parse("minecraft:"+std::string(Glazed_Tiles::java_names[id-Glazed_Tiles::first])+"[facing=up]",[](auto)->std::optional<B>{return {};});
        ck(!bad,"vertical direction rejected");
    }
    ck(glfwInit(),"glfw");glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* win=glfwCreateWindow(64,64,"pattern placement",nullptr,nullptr);ck(win,"window");
    World_Settings s;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    World_File file(path/"world.json");ck(file.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    const V pos[4]={{8,240,8},{13,240,8},{18,240,8},{23,240,8}};
    const glm::vec3 directions[4]={{0,0,-1},{1,0,0},{0,0,1},{-1,0,0}};
    {
        Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
        w.set_world_generator(g);w.set_world_storage(file,g->get_storage_key());w.set_vertical_radius(2);
        auto c=w.get_chunk_coords_for_world(8,240,8);auto end=std::chrono::steady_clock::now()+30s;
        while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<end){w.update_player_position(8,240,8);std::this_thread::sleep_for(5ms);}
        ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident section");
        Input_Manager input(win);Renderer renderer;Dropped_Item_Manager drops;Player player;player.set_position({3.5f,240,3.5f});
        Inventory inv;inv.set_mode(Game_Mode::Survival);auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
        for(unsigned d=0;d<4;++d){
            auto p=pos[d];ck(w.set_block_world(p.x,p.y-1,p.z,B::Stone),"support");
            if(w.get_block_world(p.x,p.y,p.z)!=B::Air)ck(w.set_block_world(p.x,p.y,p.z,B::Air),"clear");
            *hand={B(Glazed_Tiles::first+d),2};Block_Interaction interaction;interaction.set_place_block(inv.get_selected_block());
            const auto target=glm::vec3(p)+glm::vec3(.5f,0,.5f);
            const auto eye=target+glm::vec3(0,2,0)+directions[d]*2.f;
            input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_RELEASE);input.update();
            input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_PRESS);input.update();
            ck(input.latch_tick_input(true),"latch");input.begin_tick_input();
            interaction.update(.25f,eye,glm::normalize(target-eye),input,player,w,renderer,inv,drops);
            input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_RELEASE);input.update();
            ck(w.get_block_world(p.x,p.y,p.z)==B(Glazed_Tiles::first+d)&&w.get_block_meta_world(p.x,p.y,p.z)==d&&hand->count==1,"actual placement facing and consumed one item");
        }
        ck(w.save_all(),"save");
    }
    Chunk_Block_Grid saved;
    ck(file.load_chunk(0,7,0,g->get_storage_key(),saved),"read saved section");
    for(unsigned d=0;d<4;++d){
        auto p=pos[d]-V(0,224,0);
        ck(saved.get(p.x,p.y,p.z)==B(Glazed_Tiles::first+d)&&saved.get_meta(p.x,p.y,p.z)==d,"exact persisted pattern orientation");
    }
    glfwDestroyWindow(win);glfwTerminate();
    std::cout<<"PASS "<<checked<<" material sample pairs, 64 command directions, actual four placement directions and Rust save.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
