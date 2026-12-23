// Production-linked, headless Survival combat fixture.
// From OptiCraft source root after a normal Release/Ninja build:
//   python3 tools/link_mesh_fixture.py build build/sweep_native tests/integration/sweep_native.cpp
//   (cd build && ./sweep_native ./new-sweep-world)
// Last argument is a new disposable path. No user saves are opened.
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/village/Village_System.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <new>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace fs=std::filesystem;
using namespace std::chrono_literals;
using B=Block_Types;
using R=Wild_Mob_Save::Record;
using Group=Wild_Mob_Save::Group;
// Inject only the native drop-owner's minimum fresh publication reservation.
// Keep reset thread-local; worker allocations and fixture setup are untouched.
static thread_local bool reject_publication=false;
static thread_local unsigned rejected=0;
void* operator new(std::size_t n){
    if(reject_publication&&n==16*sizeof(Dropped_Item)){++rejected;throw std::bad_alloc{};}
    if(void* p=std::malloc(n?n:1))return p;
    throw std::bad_alloc{};
}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p)noexcept{std::free(p);}
void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,std::size_t)noexcept{std::free(p);}
void operator delete[](void* p,std::size_t)noexcept{std::free(p);}

constexpr glm::vec3 player{8.5f,8.f,12.5f};
constexpr glm::vec3 primary{8.5f,8.f,10.0f};
constexpr glm::vec3 right{9.55f,8.f,10.35f},left{7.43f,8.f,9.9f},farther{9.77f,8.f,9.55f},fourth{7.15f,8.f,9.65f};
constexpr glm::vec3 behind{8.5f,8.f,13.50f},wide{11.2f,8.f,11.8f},wall{7.25f,8.f,10.45f},animal{8.8f,8.f,9.05f};
void ck(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
void eq(float v,float expected,const char* why){
    if(std::abs(v-expected)>0.0005f){
        std::cerr<<why<<": actual "<<v<<", expected "<<expected<<'\n';throw std::runtime_error(why);
    }
}
std::vector<R> rows(const Mobs_Update& mobs){
    std::ostringstream out;mobs.save_wild(out);std::istringstream in(out.str());
    Wild_Mob_Save::Store records;records.load(in);
    std::vector<R> result;records.each([&](const auto& r){result.push_back(r);});return result;
}
float hp(const std::vector<R>& saved,glm::vec3 target,Group group=Group::Hostile){
    for(const auto& r:saved)if(r.group==group&&glm::distance(r.position,target)<.04f)return r.hp;
    throw std::runtime_error("expected living actor missing from ordinary saved mob rows");
}
void spawn(Mobs_Update& m,Chunk_Manager& w,glm::vec3 q,B egg=B::Zombie_Spawn_Egg){
    ck(m.spawn_from_egg(egg,q,w),"normal spawn egg actor");
}
void seed_targets(Mobs_Update& m,Chunk_Manager& w,Dropped_Item_Manager& drops,
                  std::initializer_list<glm::vec3> positions){
    std::ostringstream out;out<<Wild_Mob_Save::magic<<'\n';
    for(const auto& q:positions){
        R r;r.group=Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.position=q;r.hp=20;
        ck(Wild_Mob_Save::valid(r),"ordinary deterministic defense-free resident row");
        Wild_Mob_Save::write(out,r);
    }
    std::istringstream in(out.str());m.load_wild(in);
    Mob_Player_View viewer;viewer.position=player;viewer.overworld=false;viewer.survival=true;viewer.spawn_radius=5;
    for(int step=0;step<6&&std::size_t(m.debug_counts().hostile)<positions.size();++step)
        m.update_tick(0.f,viewer,w,drops);
    ck(std::size_t(m.debug_counts().hostile)==positions.size(),"all fixture hostiles awake in resident chunk");
}
static void exercise(Chunk_Manager& w);
int main(int argc,char** argv)try{
    ck(argc==2,"expected a new disposable path");
    const auto path=fs::absolute(argv[1]);ck(fs::create_directories(path),"refuse existing save path");
    auto& atlases=Atlas_Registry::get_instance();
    ck(atlases.load_all("assets/atlases",false)>0,"atlases");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    World_File terrain(path/"world.json");World_Settings st;st.dimension="superflat";st.seed=31237;st.generation_algorithm=9;
    ck(terrain.save(st),"isolated world settings");
    auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);gen->set_generation_algorithm(9);
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(terrain,gen->get_storage_key());
    w.set_vertical_radius(2);w.set_texture_atlas(*atlases.get_atlas("blocks_main"));
    const auto until=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<until){
        w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(8ms);
    }
    ck(w.is_chunk_loaded(0,0,0),"resident fixture section");
    auto block=[&](int x,int y,int z,B b){if(w.get_block_world(x,y,z)!=b)ck(w.set_block_world(x,y,z,b),"edit disposable pen");};
    for(int x=4;x<=15;++x)for(int z=5;z<=15;++z){
        block(x,7,z,B::Stone);
        for(int y=8;y<=12;++y)block(x,y,z,B::Air);
    }
    exercise(w);return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
constexpr B sword=static_cast<B>(95), axe=static_cast<B>(93);
static auto punch(Mobs_Update& mobs,Chunk_Manager& w,Dropped_Item_Manager& drops,int level=0,
                  bool ready=true,B tool=sword,float projectile=0.f,float modifier=0.f,bool survival=true,float speed=0.f){
    Mob_Interact_Input in;in.player.position=player;in.player.forward={0,0,-1};
    in.player.survival=survival;in.player.melee_strength=modifier;in.player.horizontal_speed=speed;in.world=&w;
    in.block_targets_entity=true;in.left_click=true;in.survival=survival;in.projectile_damage=projectile;
    in.eye=player+glm::vec3(0,1.15f,0);in.look_dir={0,0,-1};
    in.held_block=tool;in.held_stack=tool==B::Air?Item_Stack{}:Item_Stack{tool,1};
#ifndef SWEEP_BASELINE
    in.sword_sweep_ready=ready;in.held_stack.enchant_sweep=level;
#else
    (void)level;(void)ready;
#endif
    ck(mobs.aim(in.eye,in.look_dir,3.25f)>=0.f,"real eye aim finds main victim");
    return mobs.interact(in,drops);
}
#ifdef SWEEP_BASELINE
static void hit_count(const Mob_Result&,int){}
constexpr bool candidate=false;
#else
static void hit_count(const Mob_Result& r,int n){ck(r.swept_hostiles==n,"actual secondary hit count");}
constexpr bool candidate=true;
#endif
static void exercise(Chunk_Manager& w){
    ck(get_block_props(sword).tool_type==Tool_Type::Sword&&get_block_props(axe).tool_type!=Tool_Type::Sword,"registered weapon controls");
    const auto baseline_primary=[&]{
        Mobs_Update mobs;Dropped_Item_Manager drops;mobs.set_hostiles_enabled(true);seed_targets(mobs,w,drops,{primary});
        const auto prior=hp(rows(mobs),primary);const auto a=punch(mobs,w,drops,0,false);
        ck(a.damage_held_tool&&a.exhaustion>0.f&&drops.size()==0,"plain original primary hit");
        return std::pair(prior-hp(rows(mobs),primary),a.exhaustion);
    }();
    for(int level=0;level<4;++level){
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        // Deliberately reverse the resident order of the eligible sensors.
        seed_targets(mobs,w,drops,{primary,fourth,farther,right,left,behind,wide});
        spawn(mobs,w,animal,B::Pig_Spawn_Egg);
        const auto before=rows(mobs);
        const auto strike=punch(mobs,w,drops,level);
        const auto after=rows(mobs);
        eq(hp(before,primary)-hp(after,primary),baseline_primary.first,"primary only hit once, same regular melee");
        for(auto q:{right,left,farther})eq(hp(before,q)-hp(after,q),candidate?float(level+1):0.f,"secondary damage exact");
        for(auto q:{fourth,behind,wide})eq(hp(before,q)-hp(after,q),0.f,"fourth eligible or distant rear targets protected");
        eq(hp(before,animal,Group::Pig)-hp(after,animal,Group::Pig),0.f,"passive pig unharmed");
        ck(strike.damage_held_tool&&drops.size()==0,"one normal durability action and no loot on nonlethal sweep");
        eq(strike.exhaustion,baseline_primary.second,"no extra exhaustion");
        hit_count(strike,candidate?3:0);
        const auto repeat=punch(mobs,w,drops,level);
        hit_count(repeat,0);eq(hp(after,right)-hp(rows(mobs),right),0.f,"cooldown blocks repeated sweep");
        std::cout<<"PASS rank "<<level<<" real hit: closest three "<<(candidate?level+1:0)
                 <<" HP, main damage "<<baseline_primary.first<<", no extra wear/exhaustion"<<std::endl;
    }
    // The shell occludes the eye-to-secondary line while central target stays visible.
    auto wall_case=[&](bool solid){
        if(w.get_block_world(7,9,11)!=(solid?B::Stone:B::Air))
            ck(w.set_block_world(7,9,11,solid?B::Stone:B::Air),"wall control block");
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        seed_targets(mobs,w,drops,{primary,wall});
        const auto a=rows(mobs);const auto hit=punch(mobs,w,drops,3);const auto b=rows(mobs);
        eq(hp(a,primary)-hp(b,primary),baseline_primary.first,"same primary unaffected by side wall");
        eq(hp(a,wall)-hp(b,wall),candidate&&!solid?4.f:0.f,"selective stone wall suppresses splash");
        hit_count(hit,candidate&&!solid?1:0);
    };
    wall_case(true);wall_case(false);
    {
        constexpr glm::vec3 close{8.5f,8.f,11.4f}, off_axis{9.8f,8.f,12.2f}, rear{8.5f,8.f,12.95f};
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        seed_targets(mobs,w,drops,{close,off_axis,rear});
        const auto a=rows(mobs);const auto hit=punch(mobs,w,drops,3);const auto b=rows(mobs);
        ck(hp(a,close)>hp(b,close),"close primary contact");
        eq(hp(a,off_axis)-hp(b,off_axis),0.f,"nearby but outside forward arc");
        eq(hp(a,rear)-hp(b,rear),0.f,"nearby but behind attacker");
        hit_count(hit,0);
    }
    for(int mode=0;mode<6;++mode){
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        seed_targets(mobs,w,drops,{primary,right});
        if(mode==4)(void)punch(mobs,w,drops,0,false,sword,1.f); // apply real immunity without player cooldown
        const auto a=rows(mobs);
        const auto hit=punch(mobs,w,drops,3,mode!=0,mode==1?axe:sword,mode==2?2.f:0.f,mode==3?-100.f:0.f,true,mode==5?40.f:0.f);
        const auto b=rows(mobs);
        eq(hp(a,right)-hp(b,right),0.f,"unready/axe/projectile/zero-hit/invulnerable-primary controls");
        hit_count(hit,0);
        if(mode==3||mode==4)eq(hp(a,primary)-hp(b,primary),0.f,"primary HP actually unchanged");
    }
    {
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        seed_targets(mobs,w,drops,{primary,right});
        Item_Stack armor{B::Iron_Chestplate,1};
        ck(mobs.equip_hostile_armor_in_cell(glm::ivec3(glm::floor(right)),armor)&&armor.is_empty(),"real accepted armor dispenser equip");
        const auto a=rows(mobs);const auto hit=punch(mobs,w,drops,3);const auto b=rows(mobs);
        const auto reduction=std::max(.20f,1.f-.04f*float(get_block_props(B::Iron_Chestplate).armor_points));
        eq(hp(a,right)-hp(b,right),candidate?4.f*reduction:0.f,"normal target armor mitigation retained");
        hit_count(hit,candidate?1:0);
        std::cout<<"PASS wall/forward/nearby rear, unready/non-sword/projectile/zero-or-rejected-primary, normal armor multiplier "
                 <<reduction<<std::endl;
    }
    if constexpr(candidate){
        for(bool failure:{false,true}){
            Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
            std::ostringstream start;start<<Wild_Mob_Save::magic<<'\n';
            for(const auto& [position,hp]:{std::pair{primary,20.f},std::pair{right,2.f}}){
                R r;r.group=Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.position=position;r.hp=hp;
                ck(Wild_Mob_Save::valid(r),"authored vulnerable target record");
                Wild_Mob_Save::write(start,r);
            }
            std::istringstream input(start.str());mobs.load_wild(input);
            Mob_Player_View view;view.position=player;view.overworld=false;view.survival=true;view.spawn_radius=5;
            mobs.update_tick(0.f,view,w,drops);
            ck(mobs.debug_counts().hostile==2&&drops.size()==0,"two actual active restored targets");
            Item_Stack recovered{B::Iron_Chestplate,1,5};recovered.custom_name="Guard's jacket";
            ck(mobs.equip_hostile_armor_in_cell(glm::ivec3(glm::floor(right)),recovered)&&recovered.is_empty(),
               "accepted real side-target armor with preserved metadata");
            rejected=0;reject_publication=failure;
            const auto hit=punch(mobs,w,drops,3);
            reject_publication=false;
            ck(hit.damage_held_tool,"original successful main hit uses same single durability action");
            eq(hp(rows(mobs),primary),20.f-baseline_primary.first,"failed side reward cannot alter primary");
            if(failure){
                hit_count(hit,0);
                ck(rejected==1&&drops.size()==0,"exact failed live queue budget produced no partial rewards");
                eq(hp(rows(mobs),right),2.f,"side target stays alive if full reward cannot publish");
            }else{
                hit_count(hit,1);
                unsigned named=0;int xp=0;
                for(const auto& item:drops.get_items()){
                    ck(glm::distance(item.position,right)<.7f,"accepted lethal rewards appear at side victim");
                    if(item.stack.type==B::Iron_Chestplate&&item.stack.custom_name=="Guard's jacket"&&item.stack.damage==5)
                        named+=unsigned(item.stack.count);
                    xp+=item.experience;
                }
                ck(named==1&&xp>=4&&xp<=7,"recoverable armor and complete XP admitted exactly once");
                std::ostringstream persisted;drops.save(persisted);
                std::ofstream file("secondary-drops.txt");file<<persisted.str();file.close();ck(bool(file),"write actual reward save");
                std::ifstream read("secondary-drops.txt");
                Dropped_Item_Manager restored;ck(restored.load_streaming(read)&&restored.size()==drops.size(),"ordinary reward codec reload");
                const auto size=drops.size();hit_count(punch(mobs,w,drops,3),0);
                ck(drops.size()==size,"same cooldown cannot publish rewards twice");
            }
        }
        std::cout<<"PASS lethal secondary armor+XP exactly once; rejected reserve leaves side target alive and main damage committed"<<std::endl;
    }

}
