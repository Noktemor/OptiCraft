// Real game owners, pet serializer and physical-drop serializer, without a GUI.
// From the OptiCraft root after building with CMake + Ninja and Export Compile Commands:
//   python3 tools/link_mesh_fixture.py build build/horse_barding_pending tests/integration/horse_barding_pending.cpp
//   (cd build && ./horse_barding_pending ./horse-barding-disposable)
// Use a new save path every run. No X11 display or GPU context is required.
#include "mobs/Mobs_Update.h"
#include "entities/animals/Horse.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <new>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
// Only inject on the simulation thread, and only in the precise allocation
// made by reserve_publication for the first physical item. Worker allocations
// and unrelated gameplay allocation sizes must keep succeeding.
static thread_local bool reject_drop_reserve=false;
static thread_local int rejected_drop_reserves=0;
void* operator new(std::size_t n) {
    if(reject_drop_reserve&&n==16*sizeof(Dropped_Item)){
        ++rejected_drop_reserves;
        throw std::bad_alloc{};
    }
    if(auto* p=std::malloc(n?n:1))return p;
    throw std::bad_alloc{};
}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept{std::free(p);}
void operator delete[](void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}
void operator delete[](void* p,std::size_t) noexcept{std::free(p);}
using namespace std::chrono_literals;
using B=Block_Types;
constexpr glm::vec3 site{8.5f,32.f,11.5f};
static void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
static void near_value(float x,float y,const char* why){check(std::abs(x-y)<.0001f,why);}
static bool present(Chunk_Manager& w){
    const auto c=w.get_chunk_coords_for_world(int(site.x),int(site.y),int(site.z));
    return w.is_chunk_loaded(c.x,c.y,c.z);
}
static auto save_pets(const Mobs_Update& mobs) {
    std::ostringstream out;mobs.save_pets(out);check(bool(out),"pet serializer");
    return out.str();
}
static void save_both(const std::filesystem::path& dir,const Mobs_Update& mobs,const Dropped_Item_Manager& drops){
    std::filesystem::create_directories(dir);
    std::ofstream pet(dir/"pets.txt");mobs.save_pets(pet);pet.close();check(bool(pet),"write pets");
    std::ofstream drop(dir/"drops.txt");drops.save(drop);drop.close();check(bool(drop),"write world drops");
}
static void load_both(const std::filesystem::path& dir,Mobs_Update& mobs,Dropped_Item_Manager& drops){
    std::ifstream pet(dir/"pets.txt"),item(dir/"drops.txt");
    check(pet&&mobs.load_pets(pet),"reload pets");
    check(item&&drops.load_streaming(item),"reload physical drops");
}
static void expect_one(const Dropped_Item_Manager& drops){
    check(drops.size()==1&&drops.get_items().size()==1,"expected exactly one active drop, no dormant duplicate");
    const auto& item=drops.get_items().front();
    check(item.stack.type==Horse_Barding::iron&&item.stack.count==1,"the recovered item must be one iron barding");
    check(item.experience==0&&!item.thrown&&!item.collecting,"barding must be a physical, collectible drop");
    check(glm::length(item.position-site)<2.f,"drop must originate at horse");
}
static void combat(){
    Horse plain{"Plain",site},armored{"Armored",site},drowning{"Drowning",site},baby{"Baby",site};
    for(auto* h:{&plain,&armored,&drowning})h->restore_tamed(15,0,{},B::Air,B::Air,B::Air);
    auto young=Breeding_State{};young.grow_left=20;
    baby.restore_tamed(15,0,young,B::Air,B::Air,B::Air);
    check(!baby.equip_barding(Horse_Barding::iron),"juvenile rejected");
    check(!armored.equip_barding(B::Stone)&&armored.equip_barding(Horse_Barding::iron),"actual equip gate");
    check(!armored.equip_barding(Horse_Barding::diamond)&&armored.barding()==Horse_Barding::iron,"would overwrite worn armor");
    check(drowning.equip_barding(Horse_Barding::iron),"equip secondary control");
    plain.take_damage(5,site-glm::vec3(1,0,0));
    armored.take_damage(5,site-glm::vec3(1,0,0));
    drowning.take_drowning_damage(5);
    near_value(plain.get_health(),10,"unarmored hit");
    near_value(armored.get_health(),11,"iron mitigation");
    near_value(drowning.get_health(),10,"drowning should bypass armor");
    for(const auto [barding, expected]:{std::pair{Horse_Barding::gilded,11.4f},std::pair{Horse_Barding::diamond,12.2f}}){
        Horse variant{"Variant",site};
        variant.restore_tamed(15,0,{},B::Air,B::Air,B::Air);
        check(variant.equip_barding(barding),"second or third tier equip");
        variant.take_damage(5,site-glm::vec3(1,0,0));
        near_value(variant.get_health(),expected,"physical mitigation by variant");
    }
    std::cout<<"PASS Horse::equip_barding, reject duplicate/juvenile, physical hits 5 -> 4 / 3.6 / 2.8, drowning unchanged"<<std::endl;
}
int main(int argc,char** argv) try{
    check(argc==2,"usage: horse_barding_pending NEW_TEST_DIRECTORY");
    auto& atlases=Atlas_Registry::get_instance();
    check(atlases.load_all("assets/atlases",false)>0,"assets");
    const auto* atlas=atlases.get_atlas("blocks_main");
    check(atlas!=nullptr&&Block_Registry::get_instance().is_known(1234),"armor/item registry");
    auto output=std::filesystem::absolute(argv[1]);
    check(!std::filesystem::exists(output),"refuse to write to existing directory");
    std::filesystem::create_directories(output);
    const auto assets=std::filesystem::absolute("assets");
    std::error_code symlink_error;
    std::filesystem::create_directory_symlink(assets,output/"assets",symlink_error);
    if(symlink_error)std::filesystem::copy(assets,output/"assets",std::filesystem::copy_options::recursive);
    // Chunk_Manager can write a default metadata snapshot when first binding.
    std::filesystem::current_path(output);
    combat();
    World_File terrain(output/"world.json");
    World_Settings config;
    config.dimension="superflat";config.generation_algorithm=9;config.seed=31237;
    check(terrain.save(config),"fixture world settings");
    auto gen=std::make_shared<World_Generator>("Classic",config.seed,Dimension_Id::Superflat);
    gen->set_generation_algorithm(9);
    Chunk_Manager world(1,false);
    world.set_texture_atlas(*atlas);world.set_world_generator(gen);world.set_world_storage(terrain,gen->get_storage_key());
    world.set_vertical_radius(2);
    Mob_Player_View player;player.position=site;player.survival=true;player.overworld=false;
    const auto blocked=[](const glm::vec3&){return false;};

    {
        Mobs_Update mobs;
        Dropped_Item_Manager drops;
        std::istringstream input{"OC_PETS_1\nH 8.5 32 11.5 0 0 0 0 0 0 0 0 \"\" barding 1234 1\n"};
        check(mobs.load_pets(input),"valid pending-death horse should load");
        check(save_pets(mobs).find(" barding 1234 1")!=std::string::npos,"loaded pending row was already lost");
        // Positive evidence of another real section resident, but not the horse's.
        for(int i=0;i<3000&&!world.is_chunk_loaded(0,4,0);++i){
            world.update_player_position(site.x,132.f,site.z);
            std::this_thread::sleep_for(5ms);
        }
        check(world.is_chunk_loaded(0,4,0)&&!present(world),"setup missing-horse-section control");
        mobs.update_frame(.05f,player,blocked,world,&drops);
        check(drops.size()==0&&save_pets(mobs).find(" barding 1234 1")!=std::string::npos,
              "absent horse section must not publish or lose its armor");
        save_both(output/"pending",mobs,drops);
        check(world.save_all(),"save loaded terrain before leaving");
        std::cout<<"PASS pending-death owned horse roundtrips while its chunk is absent; no physical item yet"<<std::endl;
    }
    {
        Mobs_Update mobs;
        Dropped_Item_Manager drops;
        load_both(output/"pending",mobs,drops);
        for(int i=0;i<3000&&!present(world);++i){
            world.update_player_position(site.x,site.y,site.z);
            std::this_thread::sleep_for(5ms);
        }
        check(present(world),"horse section reached");
        // Simulate many frames without a drop publisher, including the entire
        // death animation. The record itself must survive the retirement sweep.
        for(int i=0;i<60;++i)mobs.update_frame(.05f,player,blocked,world,nullptr);
        check(drops.size()==0&&save_pets(mobs).find(" barding 1234 1")!=std::string::npos,
              "pending armor cannot be removed while no drop sink was provided");
        reject_drop_reserve=true;
        mobs.update_frame(.05f,player,blocked,world,&drops);
        reject_drop_reserve=false;
        check(rejected_drop_reserves==1&&drops.size()==0&&save_pets(mobs).find(" barding 1234 1")!=std::string::npos,
              "failing physical drop admission must leave a pending save row but no partial item");
        std::cout<<"PASS injected allocation failure before drop transfer: one rejection, zero drops, pending row remains"<<std::endl;
        mobs.update_frame(.05f,player,blocked,world,&drops);
        expect_one(drops);
        check(save_pets(mobs)=="OC_PETS_1\n","published armor cannot remain in pet snapshot");
        for(int i=0;i<60;++i)mobs.update_frame(.05f,player,blocked,world,&drops);
        expect_one(drops);
        save_both(output/"settled",mobs,drops);
        std::cout<<"PASS one physical armor drop after arrival; record retained before admission, absent after; repeated frames cannot duplicate"<<std::endl;
    }
    {
        Mobs_Update mobs;
        Dropped_Item_Manager drops;
        load_both(output/"settled",mobs,drops);
        check(drops.size()==1,"exactly one saved record before waking residency");
        for(int i=0;i<1000&&drops.get_items().empty();++i){
            drops.refresh_residency(world);
            std::this_thread::sleep_for(2ms);
        }
        check(save_pets(mobs)=="OC_PETS_1\n","pending pet resurrected on reopen");
        expect_one(drops);
        for(int i=0;i<60;++i)mobs.update_frame(.05f,player,blocked,world,&drops);
        expect_one(drops);
        std::cout<<"PASS real drop/pet disk reopen preserves precisely one iron armor and no dead horse"<<std::endl;
    }
    return 0;
}catch(const std::exception& e){
    std::cerr<<"FAIL "<<e.what()<<"\n";
    return 1;
}
