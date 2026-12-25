#include "world/blocks/Trophy_Head.h"
#include "world/blocks/Block_Interaction.h"
#include "world/blocks/Block_Shapes.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "rendering/vulkan/resources/VulkanBlockCatalog.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Player.h"
#include "entities/player/Inventory.h"
#include "input/Input_Manager.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using K=Hostile_Kind;using V=glm::ivec3;namespace T=Trophy_Head;using namespace std::chrono_literals;
static void ck(bool b,const char* why){if(!b)throw std::runtime_error(why);}
static bool same(glm::vec4 a,glm::vec4 b){return glm::length(a-b)<1.e-6f;}
static glm::vec2 tex(glm::vec4 r,glm::vec2 p){return {r.x+(r.z-r.x)*p.x,r.y+(r.w-r.y)*p.y};}
static void catalog_test(){
    using namespace OptiCraft::Vulkan;
    auto c=GpuBlockCatalog::build(Block_Registry::get_instance());
    constexpr int horizontal[4]={Block_Face::neg_z,Block_Face::pos_x,Block_Face::pos_z,Block_Face::neg_x};
    size_t samples=0;
    for(auto id:{T::zombie,T::skeleton}){
        const auto& p=get_block_props(id);ck(p.shape==Block_Shape::TrophyHead&&p.orientation==Block_Orientation::Facing&&p.uses_meta&&p.is_solid&&!p.is_opaque&&!p.is_item,"registered trophy");
        const auto& d=c.blocks[unsigned(id)];ck(d.shape==52&&d.metaStride==6&&(d.flags&VisualMeta)&&c.opaqueMesherFlags[unsigned(id)]==0,"actual GPU shape/meta");
        for(unsigned face=0;face<4;++face)for(unsigned meta:{face,face|4u}){
            Shape_Box boxes[16];ck(shape_boxes(p.shape,uint8_t(meta),boxes)==1,"single head box");
            auto b=boxes[0];ck(glm::length(b.hi-b.lo-glm::vec3(.5f))<1.e-6f,"half-cube bounds");
            if(meta&4u){const V support=T::support(uint8_t(meta));for(int a=0;a<3;++a)if(support[a])ck(support[a]>0?b.hi[a]==1.f:b.lo[a]==0.f,"wall attachment box");}
            else ck(b.lo==glm::vec3(.25f,0,.25f),"floor centered");
            for(int f=0;f<6;++f){
                bool q=false;auto logical=p.resolve_face_uv(f,uint8_t(meta),q);ck(!q,"natural facing sprite");
                if(f==horizontal[face])ck(same(logical,p.textures.front),"front faces player");
                if(f==horizontal[(face+2u)&3u])ck(same(logical,p.textures.override_uv[Block_Face::pos_z]),"opposite back sprite");
                if(f==horizontal[(face+1u)&3u])ck(same(logical,p.textures.override_uv[Block_Face::pos_x]),"right side sprite");
                const auto& gpu=c.faces[d.faceBase+meta*d.metaStride+unsigned(f)];
                auto vk=glm::vec4(gpu.uv[0],gpu.uv[1],gpu.uv[2],gpu.uv[3]);ck(same(logical,vk)&&gpu.options[0]==0,"Vulkan actual atlas catalog");
                // GL shaped-vertex basis is +U along world axes. Trophy
                // rects flip U on +X,+Y,-Z to match Vulkan outside-view U.
                auto gl=logical;const bool mirror=f==0||f==2||f==5;
                if(mirror)std::swap(gl.x,gl.z);
                for(auto uv:{glm::vec2(.17f,.23f),glm::vec2(.73f,.18f),glm::vec2(.39f,.81f)}){
                    auto in=uv;if(mirror)in.x=1.f-in.x;
                    ck(glm::length(tex(gl,in)-tex(vk,uv))<1.e-6f,"same outside UV in both renderers");++samples;
                }
            }
        }
    }
    std::cout<<"PASS "<<samples<<" shaped UV sample pairs, 16 bounds, 4 facing directions per mount.\n";
}
static void loot_threshold_test(){
    for(auto kind:{K::Zombie,K::Skeleton,K::Spider,K::RimeArcher,K::DuneWorn}){
        for(int looting=0;looting<=3;++looting){
            int total=0,control=0;
            for(int i=1;i<=1000;++i){
                auto roll=[&](int low,int high){ck(low==1&&high==1000,"roll range");++control;return i;};
                if(T::drop(kind,roll,looting,true)!=B::Air)++total;
                ck(T::drop(kind,roll,looting,false)==B::Air,"no uncredited trophy");
            }
            bool valid=kind==K::Zombie||kind==K::Skeleton;
            ck(total==(valid?25+10*looting:0)&&control==(valid?1000:0),"exact threshold / unrelated zero");
        }
    }
    std::cout<<"PASS exact 2.5% to 5.5% thresholds, player credit only.\n";
}
static void wait_loaded(Chunk_Manager& w,glm::vec3 p){
    auto c=w.get_chunk_coords_for_world(int(p.x),int(p.y),int(p.z));auto until=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<until){w.update_player_position(p.x,p.y,p.z);std::this_thread::sleep_for(5ms);}
    ck(w.is_chunk_loaded(c.x,c.y,c.z),"resident");
}
static void place_test(Chunk_Manager& world){
    ck(glfwInit(),"glfw");glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    auto* win=glfwCreateWindow(64,64,"trophy placement",nullptr,nullptr);ck(win,"window");
    Input_Manager input(win);Renderer renderer;Dropped_Item_Manager drops;
    Player player;player.set_position({2.5f,705,2.5f});
    Inventory inv;inv.set_mode(Game_Mode::Survival);auto* hand=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
    std::array<glm::vec3,4> dir{{{0,0,-1},{1,0,0},{0,0,1},{-1,0,0}}};
    auto click=[&](B item,glm::vec3 eye,glm::vec3 target){
        *hand={item,2};Block_Interaction action;action.set_place_block(inv.get_selected_block());
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_RELEASE);input.update();
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_PRESS);input.update();
        ck(input.latch_tick_input(true),"latch");input.begin_tick_input();
        action.update(.25f,eye,glm::normalize(target-eye),input,player,world,renderer,inv,drops);
        input.record_mouse_button_event(GLFW_MOUSE_BUTTON_RIGHT,GLFW_RELEASE);input.update();
    };
    unsigned tests=0;
    for(auto item:{T::zombie,T::skeleton})for(bool wall:{false,true})for(unsigned d=0;d<4;++d){
        const V p{5+int(d)*6,706+(wall?2:0),item==T::zombie?8:19};
        const uint8_t meta=uint8_t(d|(wall?4:0));const V support=p+T::support(meta);
        ck(world.set_block_world(support.x,support.y,support.z,B::Stone),"support");
        if(world.get_block_world(p.x,p.y,p.z)!=B::Air)ck(world.set_block_world(p.x,p.y,p.z,B::Air),"clear");
        const auto face=glm::vec3(p)+glm::vec3(.5f,wall?.5f:0.f,.5f);
        const auto eye=wall?face+dir[d]*2.8f:face+dir[d]*2.f+glm::vec3(0,2.f,0);
        click(item,eye,wall?glm::vec3(support)+glm::vec3(.5f):face);
        ck(world.get_block_world(p.x,p.y,p.z)==item&&world.get_block_meta_world(p.x,p.y,p.z)==meta&&hand->count==1,"actual orientation and single debit");++tests;
    }
    // No ceiling mount: hitting the underside of a full cube leaves both
    // target cell and inventory unchanged.
    const V ceiling{13,712,13};ck(world.set_block_world(ceiling.x,ceiling.y,ceiling.z,B::Stone),"ceiling");
    click(T::zombie,glm::vec3(ceiling)+glm::vec3(.5f,-2.5f,.5f),glm::vec3(ceiling)+glm::vec3(.5f,.1f,.5f));
    ck(world.get_block_world(13,711,13)==B::Air&&hand->count==2,"ceiling rejected without debit");
    ck(world.save_all(),"actual placements saved");
    glfwDestroyWindow(win);glfwTerminate();
    std::cout<<"PASS "<<tests<<" actual floor/wall placements and ceiling refusal.\n";
}
static void kill_test(Chunk_Manager& world){
    using namespace Wild_Mob_Save;
    unsigned z=0,s=0;
    // Actual credited combat owner. Use Looting III on a controlled lethal
    // projectile to exercise admission; exact probabilities tested above.
    for(auto kind:{K::Zombie,K::Skeleton})for(unsigned i=0;i<320;++i){
        const bool credited=i<280;
        Mobs_Update mobs;Dropped_Item_Manager drops;
        Record r;r.group=Group::Hostile;r.kind=unsigned(kind);r.position={9.5f,705,28.5f};r.hp=20;r.tier=2;r.custom_name="Target";
        // Place-test wall/floor fixtures are elsewhere. This is a separate
        // actual loaded combat area.
        std::ostringstream text;text<<magic<<'\n';write(text,r);std::istringstream in(text.str());mobs.load_wild(in);mobs.set_hostiles_enabled(true);
        Mob_Player_View view;view.position=r.position+glm::vec3(0,0,1.9f);view.overworld=false;view.survival=false;view.night=true;
        mobs.update_tick(.05f,view,world,drops);
        ck(mobs.debug_counts().hostile==1,"one actual target");
        const auto eye=view.position+glm::vec3(0,1.4f,0);
        const auto look=glm::normalize(r.position+glm::vec3(0,1.1f,0)-eye);
        ck(mobs.aim(eye,look,4.f)>=0,"actual mob aim");
        Mob_Interact_Input hit;hit.player=view;hit.player.survival=true;hit.survival=true;hit.world=&world;hit.eye=eye;hit.look_dir=look;
        hit.block_targets_entity=true;hit.left_click=true;hit.projectile_damage=1000.f;hit.uncredited_projectile=!credited;hit.held_stack.enchant_looting=3;
        mobs.interact(hit,drops);ck(mobs.debug_counts().hostile==0,"admitted death");
        unsigned n=0;for(auto& d:drops.get_items())if(T::is_head(d.stack.type)){ck(d.stack.type==T::of(kind),"correct trophy species");n+=d.stack.count;}
        ck(n<=1&&(!n||credited),"single credited trophy");
        if(kind==K::Zombie)z+=n;else s+=n;
    }
    ck(z>0&&s>0,"both trophy paths published from real kills");
    std::cout<<"PASS actual 640 combat deaths; trophies "<<z<<" zombie, "<<s<<" skeleton; 80 uncredited controls.\n";
}
static void seed_visual(const std::filesystem::path& path){
    ck(std::filesystem::create_directories(path),"fresh world");
    World_Settings s;s.name="Trophy workshop";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=10.5f;s.player_y=8.f;s.player_z=13.5f;
    World_File file(path/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<7;++y)c.set(x,y,z,B::Stone);
    for(int x=7;x<=13;++x)for(int y=7;y<=10;++y)c.set(x,y,7,B::Stone);
    for(int x:{9,11}){c.set(x,7,9,B::Stone);c.set(x,8,9,x==9?T::zombie:T::skeleton);c.set_meta(x,8,9,2);c.set(x,9,8,x==9?T::zombie:T::skeleton);c.set_meta(x,9,8,6);}
    c.set(10,7,13,B::Stone); // elevated fixed camera, both levels in view
    // Unhang controls at side of workshop, far enough from player pickup.
    c.set(15,7,9,B::Stone);c.set(15,8,9,T::zombie);c.set_meta(15,8,9,2);
    c.set(16,9,7,B::Stone);c.set(16,9,8,T::skeleton);c.set_meta(16,9,8,6);
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"section");
    std::cout<<"PASS visual trophy workshop.\n";
}
static void verify_visual(const std::filesystem::path& path){
    World_File file(path/"world.json");World_Settings s;ck(file.load(s),"checkpoint world");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;ck(file.load_chunk(0,0,0,g.get_storage_key(),c),"saved section");
    for(int x:{9,11}){ck(c.get(x,8,9)==(x==9?T::zombie:T::skeleton)&&c.get_meta(x,8,9)==2,"floor saved");
        ck(c.get(x,9,8)==(x==9?T::zombie:T::skeleton)&&c.get_meta(x,9,8)==6,"wall saved");}
    ck(c.get(15,8,9)==B::Air&&c.get(16,9,8)==B::Air,"unsupported trophies detached");
    std::ifstream in(path/"dropped_items_superflat.txt");Dropped_Item_Manager drops;ck(bool(in)&&drops.load(in),"saved drops");
    unsigned z=0,k=0;for(auto& d:drops.get_items()){if(d.stack.type==T::zombie)z+=d.stack.count;if(d.stack.type==T::skeleton)k+=d.stack.count;}
    ck(z==1&&k==1,"exact single supported-loss drops");
    std::cout<<"PASS visual heads persisted and two exact support-loss drops.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1];const std::filesystem::path root=argv[2];
    if(mode=="seed"){seed_visual(root);return 0;}if(mode=="verify"){verify_visual(root);return 0;}
    catalog_test();loot_threshold_test();
    ck(std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Trophy test";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";
    World_File file(root/"world.json");ck(file.save(s),"settings");auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    ck(file.save_chunk(0,22,0,key,c)&&file.flush_chunks(key),"floor");
    Chunk_Manager world(1,false);world.set_world_generator(g);world.set_world_storage(file,key);world.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));world.set_load_radius(1);world.set_vertical_radius(1);
    wait_loaded(world,{10,705,10});place_test(world);kill_test(world);
    std::cout<<"PASS stage664 native trophy head systems.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
