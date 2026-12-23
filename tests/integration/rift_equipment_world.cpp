// Link against the Release game with tools/link_mesh_fixture.py; run from the
// source root, with a new disposable directory as the sole argument.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include "world/structures/End_Ship.h"
#include "world/structures/Rift_Equipment_Rewards.h"
#include "world/structures/Rift_Loot.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <thread>
#include <tuple>

namespace {
using B=Block_Types;
using V=glm::ivec3;
using Chest=Block_Entity;
constexpr unsigned seed=31337;
enum class Zone { City, Hold, Medicine };

Chest stock(V at,Zone zone){
    auto chest=Chest::make(Block_Entity_Type::Chest);
    if(zone==Zone::City)End_City_Loot::fill(chest,seed,at.x,at.y,at.z);
    else Rift_Loot::fill(chest,seed,at.x,at.z,zone==Zone::Hold?End_Ship::hold_kind:End_Ship::medicine_kind);
    return chest;
}

bool ordinary_equipment(const Chest& chest) {
    return std::any_of(chest.slots.begin(),chest.slots.end(),[](const Item_Stack& v){
        const auto k=Rift_Equipment_Rewards::primary(v.type);
        return k&&Enchanting::supports(*k,v);
    });
}
struct Site { V city,hold,medicine; };

Site choose(World_Generator& gen){
    using namespace End_City;
    for(int cx=6;cx<=20;++cx)for(int cz=-15;cz<=15;++cz){
        auto p=anchor(seed,cx,cz);
        if(!p||!End_Ship::candidate(seed,*p))continue;
        const auto point=world(*p,35,2);
        for(int y=68;y<=90;++y){
            if(gen.rift_chest_kind(point.x,y,point.z)!=End_Ship::hold_kind)continue;
            p->y=y-12;
            const auto cart=[](auto p2,int height){return V{p2.x,height,p2.z};};
            for(int v:{1,3}){
                const Site site{cart(world(*p,14,v),p->y+7),{point.x,y,point.z},
                                cart(world(*p,23,1),p->y+16)};
                if(gen.end_city_chest_at(site.city.x,site.city.y,site.city.z)&&
                   gen.rift_chest_kind(site.medicine.x,site.medicine.y,site.medicine.z)==End_Ship::medicine_kind&&
                   ordinary_equipment(stock(site.city,Zone::City))&&ordinary_equipment(stock(site.hold,Zone::Hold)))return site;
            }
        }
    }
    assert(false && "No natural Rift town and hold with equipment");return {};
}

auto scalars(const Item_Stack& s){
    return std::tie(s.type,s.count,s.damage,s.custom_name,s.coffer,s.survey_id,s.book);
}
unsigned compare(const Chest& old,const Chest& actual,bool compare_enchant=false) {
    assert(old.slots.size()==27&&actual.slots.size()==old.slots.size());
    unsigned changed=0;
    for(std::size_t i=0;i<old.slots.size();++i){
        const auto& a=old.slots[i];
        const auto& b=actual.slots[i];
        assert(scalars(a)==scalars(b));
        unsigned modifies=0;
        for(unsigned t=0;t<Enchanting::kind_count;++t){
            const auto k=static_cast<Enchanting::Kind>(t);
            const int before=Enchanting::level(a,k),after=Enchanting::level(b,k);
            if(compare_enchant){assert(before==after);continue;}
            assert(before==0);
            if(!after)continue;
            const auto primary=Rift_Equipment_Rewards::primary(b.type);
            assert(primary&&(k==*primary||k==Enchanting::Kind::Unbreaking));
            assert(after>=1&&after<=3&&Enchanting::supports(k,b));
            ++modifies;
        }
        assert(modifies<=2);
        changed+=modifies>0;
    }
    return changed;
}

void load(Chunk_Manager& world,V p){
    const auto chunk=world.get_chunk_coords_for_world(p.x,p.y,p.z);
    const auto stop=std::chrono::steady_clock::now()+std::chrono::seconds(40);
    while(!world.is_chunk_loaded(chunk.x,chunk.y,chunk.z)&&std::chrono::steady_clock::now()<stop){
        world.update_player_position(p.x+.5f,p.y+.5f,p.z+.5f);
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
    assert(world.is_chunk_loaded(chunk.x,chunk.y,chunk.z));
    assert(world.get_block_world(p.x,p.y,p.z)==B::Chest);
}

void check_world(const std::filesystem::path& dir,std::shared_ptr<World_Generator> gen,const Site& p,bool flag){
    std::filesystem::create_directories(dir);
    const World_File file(dir/"world.json");
    World_Settings settings;
    settings.seed=seed;settings.generation_algorithm=9;settings.dimension="end";
    settings.rift_equipment_rewards=flag;
    assert(file.save(settings));
    const auto json=[&]{
        std::ifstream in(file.get_path());
        return std::string(std::istreambuf_iterator<char>{in},std::istreambuf_iterator<char>{});
    };
    assert((json().find("rift_equipment_rewards")!=std::string::npos)==flag);
    auto cached_city=Chest::make(Block_Entity_Type::Chest);
    for(int pass=0;pass<2;++pass){
        World_Settings from_save;
        assert(file.load(from_save)&&from_save.rift_equipment_rewards==flag);
        Chunk_Manager world(1,false);
        world.set_world_generator(gen);
        world.set_world_storage(file,gen->get_storage_key());
        world.set_vertical_radius(1);
        // In the second legacy pass even an explicit opt-in cannot touch a
        // chest previously admitted/emptied, since its entity is already loaded.
        world.set_rift_equipment_rewards(flag||pass==1);
        auto chest=[&](V q)->Chest& {
            load(world,q);
            auto* e=world.get_block_entity(q.x,q.y,q.z);
            assert(e);
            return *e;
        };
        auto& city=chest(p.city);auto& hold=chest(p.hold);auto& medicine=chest(p.medicine);
        assert(compare(stock(p.medicine,Zone::Medicine),medicine)==0);
        if(pass==0){
            assert(compare(stock(p.city,Zone::City),city)==unsigned(flag));
            assert(compare(stock(p.hold,Zone::Hold),hold)==unsigned(flag));
            int airfoil=0,wind=0;
            for(const auto& s:hold.slots){
                airfoil+=s.type==B::Rift_Airfoil?s.count:0;
                wind+=s.type==B::Wind_Capsule?s.count:0;
            }
            assert(airfoil==1&&wind>=4&&wind<=6);
            cached_city=city;
            for(auto& s:hold.slots)s={};
            assert(world.save_all());
        }else{
            compare(cached_city,city,true);
            assert(std::all_of(hold.slots.begin(),hold.slots.end(),[](const auto& s){return s.is_empty();}));
        }
    }
}
}
int main(int argc,char** argv){
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>=2);
    const std::filesystem::path root(argv[1]);
    assert(!std::filesystem::exists(root));
    auto gen=std::make_shared<World_Generator>("Classic",seed,Dimension_Id::End);
    gen->set_generation_algorithm(9);
    const auto site=choose(*gen);
    std::cout<<"V9 seed "<<seed<<", city "<<site.city.x<<','<<site.city.y<<','<<site.city.z
             <<", hold "<<site.hold.x<<','<<site.hold.y<<','<<site.hold.z
             <<", medicine "<<site.medicine.x<<','<<site.medicine.y<<','<<site.medicine.z<<std::endl;
    check_world(root/"legacy",gen,site,false);
    check_world(root/"active",gen,site,true);
    std::cout<<"Rift equipment world PASS: real city and hold, untouched medicine/airfoil/capsules, old disabled, no retrofit or refill, same equipment on reopen\n";
}
