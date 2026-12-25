#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <random>
using B=Block_Types;
using namespace std::chrono_literals;
namespace W=Wild_Mob_Save;
namespace R=Zombie_Reinforcement;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static int count(const W::Store& s){int n=0;s.each([&](const auto&r){n+=r.group==W::Group::Hostile&&r.kind==W::zombie_kind_id;});return n;}
static std::string snapshot(Mobs_Update& m){std::ostringstream out;m.save_wild(out);ck(bool(out),"valid world snapshot");return out.str();}
static W::Store decode(const std::string& doc){std::istringstream in(doc);W::Store s;s.load(in);return s;}
static void codec(){
    for(unsigned chance=0;chance<=10;++chance){
        W::Record a;a.group=W::Group::Hostile;a.kind=0;a.tier=2;a.hp=20;a.position={4,705,4};a.reinforcement_chance=uint8_t(chance);a.custom_name="Caller";
        std::ostringstream out;out<<W::v14_magic<<'\n';W::write(out,a,14);ck(bool(out),"version 14 write");
        auto store=decode(out.str());ck(count(store)==1&&store.has_reinforcement_chances(),"version 14 record available");
        store.each([&](const auto&r){ck(r.reinforcement_chance==chance&&r.custom_name==a.custom_name,"exact chance and suffix");});
        std::ostringstream cached,uncached;store.save_sleeping(cached,14,[](const auto&){return true;});store.save_sleeping(uncached,14,[](const auto&){return true;},false);ck(cached.str()==uncached.str(),"cached identical row");
        store.wake(a.position,1,1,[](const auto&){return false;});ck(store.has_reinforcement_chances(),"failed wake retains counter");
        store.wake(a.position,1,4,[](const auto&){return true;});ck(!store.has_reinforcement_chances()&&store.count()==0,"committed wake clears counter");
        store.add(a);store.remove_if([](const auto&){return true;});ck(!store.has_reinforcement_chances(),"removed record clears counter");
        std::ostringstream old;W::write(old,a,13);ck(!old,"no loss when old writer requested");
        a.kind=1;ck(!W::valid(a),"no skeleton chance");
        ck(R::reduce(chance)==(chance>5?chance-5:0),"penalty");
        for(unsigned roll=0;roll<100;++roll)ck(R::passes(chance,roll)==(roll<chance),"probability gate");
    }
    W::Record old;old.group=W::Group::Hostile;old.kind=0;old.tier=2;old.hp=20;old.position={4,705,4};std::ostringstream legacy;legacy<<W::v13_magic<<'\n';W::write(legacy,old,13);
    auto legacy_store=decode(legacy.str());ck(count(legacy_store)==1&&!legacy_store.has_reinforcement_chances(),"legacy unrolled");
    std::mt19937 rng(12345);unsigned probes=0;
    ck(!R::find({0,0,0},rng,[&](glm::ivec3 pos){for(int k=0;k<3;++k)ck(pos[k]==0||(std::abs(pos[k])>=7&&std::abs(pos[k])<=40),"candidate axis bounds");ck(pos!=glm::ivec3(0),"not caller");++probes;return false;}),"no candidate");
    ck(probes<=50&&probes>=42,"bounded query");
    for(int diff=0;diff<3;++diff)ck(R::eligible(diff,true,true,true,true,true)==(diff==2),"hard only");
    ck(!R::eligible(2,false,true,true,true,true)&&!R::eligible(2,true,true,true,false,true)&&!R::eligible(2,true,true,true,true,false)&&!R::eligible(2,true,false,true,true,true),"all gates");
    std::cout<<"PASS version 14, 11 chance values, penalties, 1100 probability cases, old saves, cached rows and resident counter.\n";
}
static glm::vec3 at{16.5f,705.f,16.5f};
static std::string exercise(Mobs_Update& m,Chunk_Manager& chunks,int difficulty,int floor,bool credited=true,bool survive=true){
    m.clear();m.set_hostiles_enabled(true);
    Dropped_Item_Manager drops;
    ck(m.spawn_from_egg(B::Zombie_Spawn_Egg,at,chunks),"actual registered zombie egg");
    Mob_Player_View player;player.position=at+glm::vec3(0,0,2.5f);player.difficulty=difficulty;player.survival=survive;player.night=true;player.sky_brightness=0.f;player.night_light_floor=floor;player.spawn_radius=60.f;
    Mob_Interact_Input in;in.eye=player.position+glm::vec3(0,1,0);in.look_dir={0,0,-1};in.player=player;in.block_targets_entity=true;in.left_click=true;in.projectile_damage=1.f;in.survival=survive;in.uncredited_projectile=!credited;in.world=&chunks;
    ck(m.aim(in.eye,in.look_dir,4.f)>=0,"actual zombie aim");
    m.interact(in,drops);
    auto doc=snapshot(m);auto saved=decode(doc);bool hit=false;
    saved.each([&](const auto&r){if(r.position==at){hit=r.hp<hostile_stats(Hostile_Kind::Zombie).max_health;}});
    ck(hit,"actual HP change");
    return doc;
}
int main(int argc,char**argv)try{
    codec();
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"fresh fixture");
    World_File file(root/"world.json");World_Settings s;s.name="Reinforcement";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid block;for(int x=0;x<32;++x)for(int z=0;z<32;++z)block.set(x,0,z,B::Stone);
        ck(file.save_chunk(cx,22,cz,key,block),"platform");
    }
    ck(file.flush_chunks(key),"flush");
    Chunk_Manager chunks(1,false);chunks.set_world_generator(gen);chunks.set_world_storage(file,key);chunks.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));chunks.set_load_radius(1);chunks.set_vertical_radius(1);
    auto loaded=[&](){for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz)if(!chunks.is_chunk_loaded(cx,22,cz))return false;return true;};
    const auto deadline=std::chrono::steady_clock::now()+40s;
    do{chunks.update_player_position(at.x,at.y,at.z);std::this_thread::sleep_for(8ms);}while((!loaded()||!chunks.block_light_stable_for_simulation())&&std::chrono::steady_clock::now()<deadline);
    ck(loaded()&&chunks.block_light_stable_for_simulation(),"all candidate chunks and block light ready");
    Mobs_Update mobs;
    for(int difficulty:{0,1})for(int j=0;j<6;++j){auto saved=decode(exercise(mobs,chunks,difficulty,0));ck(count(saved)==1&&!saved.has_reinforcement_chances(),"easy/normal no roll");}
    for(int j=0;j<6;++j){auto saved=decode(exercise(mobs,chunks,2,0,false));ck(count(saved)==1&&!saved.has_reinforcement_chances(),"uncredited no roll");}
    for(int j=0;j<6;++j){auto saved=decode(exercise(mobs,chunks,2,0,true,false));ck(count(saved)==1&&!saved.has_reinforcement_chances(),"creative no roll");}
    for(int j=0;j<32;++j){auto saved=decode(exercise(mobs,chunks,2,15));ck(count(saved)==1&&saved.has_reinforcement_chances(),"hard illuminated spawn rejected, rolled state persists");}
    bool success=false;unsigned attempts=0;
    for(;attempts<400&&!success;++attempts){
        auto doc=exercise(mobs,chunks,2,0);
        auto saved=decode(doc);
        ck(saved.has_reinforcement_chances()&&count(saved)<=2,"one call per primary hit");
        if(count(saved)!=2)continue;
        saved.each([&](const auto&r){
            ck(r.reinforcement_chance<=5,"both participants penalized");
            if(r.position==at)return;
            auto d=r.position-(at+glm::vec3(0,0,2.5f));ck(glm::dot(d,d)>=49.f,"never near player");
            auto cell=glm::ivec3(glm::floor(r.position));ck(chunks.get_block_world(cell.x,cell.y-1,cell.z)==B::Stone&&chunks.get_block_world(cell.x,cell.y,cell.z)==B::Air,"resident floor air");
        });
        Mobs_Update restored;std::istringstream in(doc);restored.load_wild(in);
        auto reloaded=decode(snapshot(restored));ck(count(reloaded)==2&&reloaded.has_reinforcement_chances(),"owner save/load retains both");
        restored.set_hostiles_enabled(true);
        Dropped_Item_Manager restored_drops;Mob_Player_View view;
        view.position=at+glm::vec3(0,0,2.5f);view.overworld=false;view.survival=true;view.spawn_radius=64.f;view.difficulty=2;view.night=true;view.sky_brightness=0;
        restored.update_tick(.05f,view,chunks,restored_drops);
        ck(restored.aim(view.position+glm::vec3(0,1,0),{0,0,-1},4.f)>=0,"caller woke as actual aimable entity");
        auto awake=decode(snapshot(restored));ck(count(awake)==2&&awake.has_reinforcement_chances(),"awake owner retained chances");
        std::vector<unsigned> old_chances,new_chances;saved.each([&](const auto&r){old_chances.push_back(r.reinforcement_chance);});awake.each([&](const auto&r){new_chances.push_back(r.reinforcement_chance);});std::sort(old_chances.begin(),old_chances.end());std::sort(new_chances.begin(),new_chances.end());ck(old_chances==new_chances,"exact chance across sleeping and awake owner");
        success=true;
    }
    ck(success,"actual hard attack admitted reinforcement");
    std::cout<<"PASS actual HP-credited Hard spawn after "<<attempts<<" trials, light/normal/uncredited/creative gates, only one spawn, both penalties persisted.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
