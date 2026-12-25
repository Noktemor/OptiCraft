#include "world/crafting/Furnace.h"
#include "world/blocks/Block_Entity_Store.h"
#include "world/logic/Hopper.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
using B=Block_Types;
using E=Block_Entity_Type;
static void ck(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    auto& recipes=Smelting_Registry::get_instance();
    auto f=Block_Entity::make(E::Furnace);
    f.slots[0]={B::Iron_Ore,10};f.slots[1]={B::Coal,2};
    ck(recipes.find(B::Iron_Ore)&&recipes.find(B::Iron_Ore)->xp_hundredths==70,"real data XP");
    ck(recipes.find(B::Gold_Ore)&&recipes.find(B::Gold_Ore)->xp_hundredths==100,"real gold XP");
    auto h=Block_Entity::make(E::Hopper);
    for(unsigned i=0;i<10;++i){
        ck(!Furnace::tick(f,5.f,recipes).completed&&f.furnace_xp_hundredths==70*i,"no speculative credit");
        ck(Furnace::tick(f,5.f,recipes).completed&&f.furnace_xp_hundredths==70*(i+1),"one credit per committed smelt");
        ck(Hopper::pull(f,h)&&f.slots[2].is_empty()&&f.furnace_xp_hundredths==70*(i+1),"hopper retains ledger");
    }
    ck(h.slots[0].type==B::Iron_Ingot&&h.slots[0].count==10,"physical output count");
    f.slots[0]={B::Gold_Ore,1};f.slots[2]={B::Stone,64};
    ck(!Furnace::tick(f,10.f,recipes).completed&&f.furnace_xp_hundredths==700,"blocked output never credits");
    f.slots[2]={};
    ck(Furnace::tick(f,10.f,recipes).completed&&f.furnace_xp_hundredths==800,"mixed recipe credit");
    const auto path=std::filesystem::path(argv[1]);
    Block_Entity_Map m,loaded;
    m.emplace(glm::ivec3{1,2,3},f);
    ck(Block_Entity_Store::save(path,m)&&Block_Entity_Store::load(path,loaded),"actual entity store round trip");
    auto& r=loaded.at({1,2,3});
    ck(r.furnace_xp_hundredths==800&&r.slots[2].type==B::Gold_Ingot,"persisted mixed ledger");
    r.slots[0]={B::Gold_Ore,1};r.slots[2]={};r.furnace_xp_hundredths=std::numeric_limits<uint32_t>::max()-99;
    ck(!Furnace::tick(r,10.f,recipes).completed&&r.slots[0].count==1&&r.slots[2].is_empty(),"overflow fail closed");
    for(const char* invalid:{"-1","4294967296","1.5","\"bad\""}){
        std::ofstream out(path);out<<"{\"entities\":[{\"x\":1,\"y\":2,\"z\":3,\"type\":\"furnace\",\"furnace_xp_hundredths\":"<<invalid<<",\"slots\":[]}]}";out.close();
        ck(!Block_Entity_Store::load(path,loaded)&&loaded.at({1,2,3}).furnace_xp_hundredths==std::numeric_limits<uint32_t>::max()-99,"invalid persisted ledger fails closed");
    }
    std::ofstream old(path);old<<"{\"entities\":[{\"x\":1,\"y\":2,\"z\":3,\"type\":\"furnace\",\"slots\":[]}]}";old.close();
    ck(Block_Entity_Store::load(path,loaded)&&loaded.at({1,2,3}).furnace_xp_hundredths==0,"old furnace starts empty ledger");
    std::cout<<"PASS 11 actual smelts, 10 hopper pulls, blocked output, mixed ledger 800, exact persistence, overflow and four malformed snapshots.\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
