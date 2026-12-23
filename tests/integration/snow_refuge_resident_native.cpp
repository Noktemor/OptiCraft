#ifdef NDEBUG
#undef NDEBUG
#endif
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "mobs/village/Village_System.h"
#include "entities/player/Inventory.h"
#include <chrono>
#include <cassert>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <thread>
using B=Block_Types;
using V=glm::ivec3;

struct Resident {
    uint64_t id=0; glm::vec3 position{}; float health=0.f; Villager_Curse::State curse;
};
static Resident resident(const Village_System& owner){
    std::istringstream saved(owner.serialize());std::string line;
    assert(std::getline(saved,line)&&line.starts_with("VILLAGE_1 "));
    Resident out;
    while(std::getline(saved,line)){
        std::istringstream row(line);char tag=0;
        if(!(row>>tag)||tag!='R')continue;
        assert(!out.id);
        assert(row>>out.id>>out.position.x>>out.position.y>>out.position.z);
        for(int i=0,tmp;i<9;++i)assert(row>>tmp);
        float age,cooldown;std::string effects;
        assert(row>>age>>out.health>>cooldown>>std::quoted(effects));
        assert(Villager_Curse::read_suffix(row,out.curse));
    }
    return out;
}

int main(int argc,char** argv){
    assert(argc==5);
    const uint32_t seed=static_cast<uint32_t>(std::stoul(argv[1]));
    const V marker{std::stoi(argv[2]),std::stoi(argv[3]),std::stoi(argv[4])};
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    auto original=std::make_shared<World_Generator>("Classic",seed,Dimension_Id::Overworld);
    original->set_generation_algorithm(9);original->set_classic_landmarks(true);
    assert(original->nearby_snow_refuge_residents(marker.x,marker.y,marker.z,24).empty());
    auto gen=std::make_shared<World_Generator>("Classic",seed,Dimension_Id::Overworld);
    gen->set_generation_algorithm(9);gen->set_classic_landmarks(true);
    gen->set_snow_refuges(true);
    const auto candidates=gen->nearby_snow_refuge_residents(marker.x,marker.y,marker.z,24);
    assert(candidates.size()==1&&candidates.front()==marker);
    Chunk_Manager world(2,false);
    world.set_world_generator(gen);world.set_vertical_radius(1);
    const auto p=glm::vec3(marker)+glm::vec3(.5f,0,.5f);
    const auto player=p+glm::vec3(0,2,4);
    const auto room_is_loaded=[&](){
        for(int dy=-1;dy<=1;++dy){
            const V section=world.get_chunk_coords_for_world(marker.x,marker.y+dy,marker.z);
            if(!world.is_chunk_loaded(section.x,section.y,section.z))return false;
        }
        return true;
    };
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(25);
    while(!room_is_loaded()&&std::chrono::steady_clock::now()<deadline){
        world.update_player_position(player.x,player.y,player.z);
        std::this_thread::sleep_for(std::chrono::milliseconds(9));
    }
    assert(room_is_loaded());
    assert(world.get_block_world(marker.x,marker.y-1,marker.z)==B::Sun_Stone);
    assert(world.get_block_world(marker.x,marker.y,marker.z)==B::Air);
    assert(world.get_block_world(marker.x,marker.y+1,marker.z)==B::Air);
    Mob_Nav::System nav;
    const auto tick=[&](Village_System& village,int count){
        unsigned recovered=0;
        for(int i=0;i<count;++i) recovered+=village.tick(.05f,player,true,world,nav,{}, {},1.f,nullptr,false).recovered;
        return recovered;
    };
    Village_System fresh;
    assert(tick(fresh,2)==0);
    const auto first=resident(fresh);
    assert(first.id&&first.position==p&&first.health==14.f&&first.curse.phase==Villager_Curse::Phase::Cursed);
    assert(tick(fresh,35)==0&&resident(fresh).id==first.id);
    Village_System reopened;
    reopened.deserialize(fresh.serialize());
    assert(tick(reopened,35)==0&&resident(reopened).id==first.id);
    const auto weakness=potion_of(B::Weakness_Splash);assert(weakness);
    assert(reopened.splash_potion(p+glm::vec3(0,.9f,0),.6f,*weakness,[](auto,auto){return true;})==1);
    assert(reopened.aim(p+glm::vec3(0,1.1f,2),{0,0,-1},4.f)>=0.f&&reopened.aim_is_cursed());
    Inventory inventory;inventory.set_mode(Game_Mode::Survival);
    auto* hand=inventory.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
    assert(hand);*hand=Item_Stack{B::Golden_Apple,2};
    std::string feedback;
    assert(reopened.use_cure_apple(inventory,true,feedback)&&hand->count==1&&
           resident(reopened).curse.phase==Villager_Curse::Phase::Curing);
    assert(tick(reopened,150)==0);
    Village_System curing;
    curing.deserialize(reopened.serialize());
    assert(resident(curing).id==first.id&&resident(curing).curse.seconds>12.4f);
    assert(tick(curing,253)==1&&resident(curing).id==first.id&&
           resident(curing).curse.phase==Villager_Curse::Phase::Well);
    const auto next=resident(curing).position;
    assert(curing.splash_potion(next+glm::vec3(0,.9f,0),.6f,{Status_Effect::Instant_Damage,0.f,0},
                                 [](auto,auto){return true;},100)==1);
    assert(!resident(curing).id);
    Village_System after_death;
    after_death.deserialize(curing.serialize());
    assert(tick(after_death,80)==0&&!resident(after_death).id);
    std::cout<<"PASS natural marker: one unchanged resident ID through replay and cure; no respawn after death/reopen\n";
}
