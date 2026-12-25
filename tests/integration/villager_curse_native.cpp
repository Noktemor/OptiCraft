// Native gameplay integration; run linked against the full CMake/Ninja game build.
// From OptiCraft root:
//   python3 tools/link_mesh_fixture.py build build/villager_curse_native tests/integration/villager_curse_native.cpp
//   (cd build && ./villager_curse_native ./villager-curse-disposable)
// The last argument must be a new directory. No user saves are read.
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include "mobs/Mobs_Update.h"
#include "mobs/village/Village_System.h"
#include "mobs/village/Village_Offer_Value.h"
#include "mobs/village/Villager_Curse.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
namespace fs=std::filesystem;
using namespace std::chrono_literals;
using B=Block_Types;
using P=Village::Profession;
constexpr glm::vec3 first{8.5f,8.f,8.4f}, second{10.0f,8.f,8.5f};
constexpr int first_id=41,second_id=74;
void ck(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
struct Resident_Row {
    glm::vec3 position{};
    int profession=0;
    float health=0;
    std::string effects;
    Villager_Curse::State curse;
};
Resident_Row lookup(const Village_System& village,int wanted) {
    std::istringstream in(village.serialize());std::string line;
    std::getline(in,line);ck(line.starts_with("VILLAGE_1 "),"legacy village header");
    while(std::getline(in,line)){
        std::istringstream r(line); std::string tag; int id=0;
        if(!(r>>tag>>id)||tag!="R"||id!=wanted)continue;
        Resident_Row v; float age,cooldown; int n;
        ck(bool(r>>v.position.x>>v.position.y>>v.position.z>>v.profession),"resident identity row");
        for(int i=0;i<8;++i)ck(bool(r>>n),"resident home/job tuple");
        ck(bool(r>>age>>v.health>>cooldown>>std::quoted(v.effects)),"resident age/health/effects");
        ck(Villager_Curse::read_suffix(r,v.curse),"resident curse suffix");
        return v;
    }
    throw std::runtime_error("resident vanished from owner");
}
void write_save(const Village_System& village,const fs::path& p){
    std::ofstream out(p);out<<village.serialize();out.close();ck(bool(out),"write actual village serialization");
}
void read_save(Village_System& village,const fs::path& p){
    std::ifstream in(p);ck(bool(in),"reopen real village save");
    village.deserialize(std::string(std::istreambuf_iterator<char>(in),{}));
}
std::string row(int id,glm::vec3 pos,P job,glm::ivec3 station,float hp=20.f){
    std::ostringstream out;
    out<<"R "<<id<<" "<<pos.x<<" "<<pos.y<<" "<<pos.z<<" "<<int(job)
       <<" 0 0 0 0 "<<station.x<<" "<<station.y<<" "<<station.z<<" 1 600 "<<hp<<" 0\n";
    return out.str();
}
void aim(Village_System& village,glm::vec3 p){
    for(float height:{1.48f,1.10f,.70f}){
        const auto eye=p+glm::vec3(0,height,2.25f);
        if(village.aim(eye,{0,0,-1},4.f)>=0.f)return;
    }
    throw std::runtime_error("resident not reached by actual aim ray");
}
void setup(Chunk_Manager& w,World_File& file,const World_Settings& settings){
    auto gen=std::make_shared<World_Generator>("Classic",settings.seed,Dimension_Id::Superflat);
    gen->set_generation_algorithm(settings.generation_algorithm);w.set_world_generator(gen);w.set_world_storage(file,gen->get_storage_key());w.set_vertical_radius(2);
    const auto* atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");ck(atlas,"main atlas");w.set_texture_atlas(*atlas);
    const auto until=std::chrono::steady_clock::now()+20s;
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<until){
        w.update_player_position(first.x,first.y,first.z);std::this_thread::sleep_for(7ms);
    }
    ck(w.is_chunk_loaded(0,0,0),"authored village chunk loaded");
    for(int x=4;x<=15;++x)for(int z=4;z<=15;++z)ck(w.set_block_world(x,7,z,B::Stone),"author village floor");
    ck(w.set_block_world(12,8,12,static_cast<B>(Village::survey_desk_id)),"author valid survey job");
    ck(w.set_block_world(13,8,12,static_cast<B>(427)),"author valid librarian job");
}
static void exercise(Chunk_Manager& w,const fs::path& p);
int main(int argc,char** argv)try{
    ck(argc==2,"expected one new path");
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"fixture assets");
    const auto p=fs::absolute(argv[1]);ck(!fs::exists(p),"refuse existing path");
    fs::create_directories(p);const auto assets=fs::absolute("assets");
    std::error_code ec;fs::create_directory_symlink(assets,p/"assets",ec);
    if(ec)fs::copy(assets,p/"assets",fs::copy_options::recursive);
    fs::current_path(p);
    World_File terrain(p/"world.json");World_Settings st;st.dimension="superflat";st.seed=31337;st.generation_algorithm=9;
    ck(terrain.save(st),"authored terrain settings");
    Chunk_Manager w(1,false);setup(w,terrain,st);
    exercise(w,p);
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
static bool cursed(const Village_System& v,int id){return Villager_Curse::active(lookup(v,id).curse);}
static void exercise(Chunk_Manager& w,const fs::path& p){
    const auto config="VILLAGE_1 100\n"+row(first_id,first,P::Surveyor,{12,8,12},1.f)+
        row(second_id,second,P::Librarian,{13,8,12});
    Village_System v;v.deserialize(config);
    ck(v.resident_count()==2&&!cursed(v,first_id),"legacy healthy household");
    std::string feedback;
    aim(v,first);ck(v.interact(true,false,first,{},true,feedback)&&v.trade_open()&&v.trader()->id==first_id,
                    "healthy surveyed resident tradable before contact");
    auto spawn=[&](Mobs_Update& mobs,B egg,glm::vec3 pos){
        mobs.set_hostiles_enabled(true);ck(mobs.spawn_from_egg(egg,pos,w),"hostile spawn egg");
    };
    const glm::vec3 behind=first+glm::vec3(0,0,-1.42f);
    const auto zombie=B::Zombie_Spawn_Egg;
    {
        Mobs_Update skeleton;spawn(skeleton,B::Skeleton_Spawn_Egg,behind);
        ck(skeleton.zombies_contact_villagers(v,w,first,2)==0&&lookup(v,first_id).health==1.f,"skeleton cannot curse");
        Mobs_Update higher;spawn(higher,zombie,behind+glm::vec3(0,5,0));
        ck(higher.zombies_contact_villagers(v,w,first,2)==0&&lookup(v,first_id).health==1.f,"different floor cannot curse");
        Village_System golem;golem.deserialize("VILLAGE_1 100\nG 88 8.5 8 8.5 8.5 8 8.5 100 \"\"\n");
        Mobs_Update near_golem;spawn(near_golem,zombie,behind);
        const auto before=golem.serialize();
        ck(golem.golem_count()==1&&near_golem.zombies_contact_villagers(golem,w,first,2)==0&&
           golem.serialize()==before,"golem cannot be cursed");
    }
    Mobs_Update mobs;spawn(mobs,zombie,behind);
    for(int y=8;y<=10;++y)ck(w.set_block_world(8,y,7,B::Stone),"author opaque wall");
    ck(mobs.zombies_contact_villagers(v,w,first,2)==0&&!cursed(v,first_id)&&lookup(v,first_id).health==1.f,
       "opaque wall blocks resident contact");
    for(int y=8;y<=10;++y)ck(w.set_block_world(8,y,7,B::Air),"remove opaque wall");
    ck(mobs.zombies_contact_villagers(v,w,first,2)==1&&v.resident_count()==2&&cursed(v,first_id)&&
       !cursed(v,second_id)&&!v.trade_open(),"same resident changes state; old trade revoked");
    ck(lookup(v,first_id).profession==int(P::Surveyor)&&lookup(v,first_id).health==14.f,"stable profession and reset health survive curse");
    Village_System cooldown_target;
    cooldown_target.deserialize("VILLAGE_1 100\n"+row(first_id,first,P::Surveyor,{12,8,12}));
    ck(mobs.zombies_contact_villagers(cooldown_target,w,first,2)==0&&lookup(cooldown_target,first_id).health==20.f,
       "same zombie cannot damage a second eligible target during its active cooldown");
    Mobs_Update different;spawn(different,zombie,behind);
    ck(different.zombies_contact_villagers(cooldown_target,w,first,2)==0&&lookup(cooldown_target,first_id).health<20.f,
       "same contact geometry valid for a fresh zombie; first cooldown was per attacker");
    // Actual attacks through the existing mob owner on all three difficulties.
    unsigned normal_turned=0;
    for(int difficulty=0;difficulty<=2;++difficulty){
        const int trials=difficulty==1?80:4;
        for(int i=0;i<trials;++i){
            Village_System other;other.deserialize(config);
            Mobs_Update attacker;spawn(attacker,zombie,behind);
            const auto turned=attacker.zombies_contact_villagers(other,w,first,difficulty);
            if(difficulty==0)ck(turned==0,"easy never infects");
            if(difficulty==2)ck(turned==1,"hard always infects");
            if(difficulty==1)normal_turned+=turned;
            if(turned)ck(cursed(other,first_id)&&lookup(other,first_id).profession==int(P::Surveyor),"turned keeps role");
            else ck(other.serialize().find("R 41 ")==std::string::npos,"dead resident not saved");
            ck(other.serialize().find("R 74 ")!=std::string::npos,"other resident preserved");
            ck(attacker.zombies_contact_villagers(other,w,first,difficulty)==0,"no second decision after lethal strike");
            attacker.shutdown();
        }
    }
    ck(normal_turned>=25&&normal_turned<=55,"normal approximately half");
    std::cout<<"PASS easy 0/4, normal "<<normal_turned<<"/80, hard 4/4 actual lethal strikes\n";
    std::cout<<"PASS production zombie owner: lethal turn in place, id/job, independent cooldown, wall/floor/skeleton/golem controls\n";
    write_save(v,p/"cursed.txt");Village_System active;read_save(active,p/"cursed.txt");
    ck(cursed(active,first_id)&&lookup(active,first_id).profession==int(P::Surveyor),"legacy-compatible cursed save reopened");
    Inventory bag;bag.set_mode(Game_Mode::Survival);
    auto* hand=bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
    *hand={B::Golden_Apple,3};aim(active,first);
    ck(active.aim_is_cursed(),"actual aim selects cursed resident");
    (void)active.interact(true,false,first,{},true,feedback);
    ck(!active.trade_open()&&!active.trade(0,bag,feedback),"can't trade while cursed");
    (void)active.use_cure_apple(bag,true,feedback);
    ck(hand->count==3&&lookup(active,first_id).curse.phase==Villager_Curse::Phase::Cursed,"no weakness, no apple usage");
    Mob_Nav::System nav;
    auto step=[&](Village_System& who,int ticks){
        unsigned recovered=0;
        for(int i=0;i<ticks;++i)recovered+=who.tick(.05f,first,true,w,nav,{}, {},1.f,nullptr,false).recovered;
        return recovered;
    };
    auto weaken=[&](Village_System& who,Potion_Info effect){
        const auto position=lookup(who,first_id).position;
        ck(who.splash_potion(position+glm::vec3(0,.9f,0),.55f,effect,[](auto,auto){return true;})==1,
           "actual splash route hits one resident");
        aim(who,position);
    };
    weaken(active,{Status_Effect::Weakness,.12f,0});
    ck(step(active,4)==0,"short timed weakness expires without conversion");
    aim(active,lookup(active,first_id).position);
    (void)active.use_cure_apple(bag,true,feedback);
    ck(hand->count==3&&lookup(active,first_id).curse.phase==Villager_Curse::Phase::Cursed,"expired weakness rejected");
    const auto real=potion_of(B::Weakness_Splash);ck(real.has_value(),"registered inventory weakness splash");
    weaken(active,*real);
    *hand={B::Enchanted_Golden_Apple,2};(void)active.use_cure_apple(bag,true,feedback);
    ck(hand->count==2&&lookup(active,first_id).curse.phase==Villager_Curse::Phase::Cursed,"enchanted apple rejected");
    *hand={B::Golden_Apple,3};
    ck(active.use_cure_apple(bag,true,feedback)&&hand->type==B::Golden_Apple&&hand->count==2&&
       lookup(active,first_id).curse.phase==Villager_Curse::Phase::Curing,"validated weak resident consumes exactly one normal apple");
    (void)active.use_cure_apple(bag,true,feedback);
    ck(hand->count==2,"second apple does not restart/consume");
    ck(step(active,150)==0,"not healed prematurely after 7.5 seconds");
    const float retained=lookup(active,first_id).curse.seconds;
    ck(retained>12.4f&&retained<12.6f,"7.5 seconds from initial 20-second cure saved");
    write_save(active,p/"curing.txt");Village_System reopened;read_save(reopened,p/"curing.txt");
    {std::ofstream out(p/"inventory.txt");out<<bag.serialize();out.close();ck(bool(out),"write inventory with committed apple");}
    Inventory saved_bag;saved_bag.set_mode(Game_Mode::Survival);
    {std::ifstream in(p/"inventory.txt");ck(bool(in),"reopen consumed item inventory");
     saved_bag.deserialize(std::string(std::istreambuf_iterator<char>(in),{}));}
    ck(saved_bag.get_panel_slot(Inventory::k_panel_hotbar_start).count==2&&
       saved_bag.has_resource(B::Golden_Apple,2)&&!saved_bag.has_resource(B::Golden_Apple,3),"reopened inventory has exactly the two unspent apples");
    ck(lookup(reopened,first_id).curse.seconds==retained,"curing timer round trips exactly");
    aim(reopened,lookup(reopened,first_id).position);(void)reopened.interact(true,false,first,{},true,feedback);
    ck(!reopened.trade_open()&&!reopened.trade(0,bag,feedback),"curing resident in reloaded save still cannot trade");
    Village_System unloaded;
    const auto distant=row(first_id,{1024.5f,8.f,1024.5f},P::Surveyor,{1028,8,1028});
    unloaded.deserialize("VILLAGE_1 100\n"+distant.substr(0,distant.size()-1)+" \"\" curse 2 12.5\n");
    ck(unloaded.resident_count()==1&&step(unloaded,21)==0&&
       lookup(unloaded,first_id).curse.seconds==12.5f,"unloaded cure clock remains paused");
    ck(step(reopened,240)==0&&cursed(reopened,first_id),"no premature completion after 12 seconds of reopened clock");
    ck(step(reopened,11)==1&&!cursed(reopened,first_id)&&step(reopened,3)==0,
       "exactly one completion after remaining active time");
    ck(reopened.resident_count()==2&&lookup(reopened,first_id).profession==int(P::Surveyor)&&
       lookup(reopened,second_id).profession==int(P::Librarian),"same two residents and professions");
    write_save(reopened,p/"healthy.txt");Village_System healthy;read_save(healthy,p/"healthy.txt");
    aim(healthy,lookup(healthy,first_id).position);
    ck(!healthy.aim_is_cursed()&&healthy.interact(true,false,first,{},true,feedback)&&healthy.trade_open()&&healthy.trader()->id==first_id,
       "same qualified trade reopened on reload");
    ck(healthy.trader()->reputation.score()==125,"actual paid cure grants major and minor positive gossip");
    unsigned slot=0;for(;slot<2;++slot)if(Village::offer_at(P::Surveyor,slot,healthy.trader()->stock.key).cost==int(B::Paper))break;
    if(slot==2)slot=0;
    const auto offer=Village::offer_value(P::Surveyor,slot,healthy.trader()->stock.key);
    const int cost=healthy.trader()->stock.price(slot,offer.offer,max_stack_for(B(offer.offer.cost)),
        healthy.trader()->reputation.special_price(offer.offer.cost_count,offer.offer.price_multiplier));
    ck(cost<=offer.offer.cost_count&&saved_bag.try_add_stack_exact({B(offer.offer.cost),cost})&&healthy.trade(slot,saved_bag,feedback),
       "real cured resident trades at discounted price");
    ck(healthy.trader()->reputation.score()==127,"exact trade gossip added to cure gratitude");
    ck(saved_bag.has_resource(B::Golden_Apple,2)&&!saved_bag.has_resource(B::Golden_Apple,3)&&!cursed(healthy,first_id),
       "remaining apples unchanged only one consumed");
    std::cout<<"PASS timed Weakness + exactly one plain apple, save/reopen with 12.5 s remaining, one recovery, original trade\n";
}
