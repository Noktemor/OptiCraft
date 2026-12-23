#include "rendering/atlas/Atlas_Registry.h"
#include "entities/hostile/Hostile_Mob.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/blocks/Container_Session.h"
#include "world/crafting/Infusion.h"
#include "world/structures/Nether_Watch.h"
#include "world/structures/Nether_Structures.h"
#include "mobs/Mobs_Update.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <thread>
using V=glm::ivec3;
using B=Block_Types;
static void load(Chunk_Manager& w,V p){
 const auto k=w.get_chunk_coords_for_world(p.x,p.y,p.z);
 const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(25);
 while(!w.is_chunk_loaded(k.x,k.y,k.z)&&std::chrono::steady_clock::now()<end){
     w.update_player_position(p.x+.5f,p.y+.5f,p.z+.5f);std::this_thread::sleep_for(std::chrono::milliseconds(8));
 }
 assert(w.is_chunk_loaded(k.x,k.y,k.z));
}
static auto rows(const Mobs_Update& m){
 std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());std::string line;
 assert(std::getline(in,line));
 const int version=line==Wild_Mob_Save::magic?10:9;assert(version==10||line==Wild_Mob_Save::v9_magic);
 std::vector<Wild_Mob_Save::Record> records;
 while(std::getline(in,line)){
    Wild_Mob_Save::Record r;std::istringstream row(line);assert(Wild_Mob_Save::read(row,r,version));records.push_back(r);
 }
 return records;
}
static auto match(const Mobs_Update& m,Hostile_Kind k,glm::vec3 post,float radius=4.f){
 std::vector<Wild_Mob_Save::Record> found;
 for(auto& r:rows(m))if(r.group==Wild_Mob_Save::Group::Hostile&&r.kind==unsigned(k)&&
                         glm::distance(r.position,post)<radius)found.push_back(r);
 return found;
}
int main(int argc,char** argv){
 using namespace Nether_Watch;
 using K=Hostile_Kind;
 assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
 const std::filesystem::path dst=argv[1];std::filesystem::create_directories(dst);
 constexpr uint32_t seed=31337;
 auto gen=std::make_shared<World_Generator>("Classic",seed,Dimension_Id::Nether);gen->set_generation_algorithm(6);
 std::array<std::optional<V>,2> locations;
 for(int z=-5;z<=5&&!(locations[0]&&locations[1]);++z)for(int x=-5;x<=5;++x){
    auto site=Nether_Structures::site(seed,x,z);if(!site)continue;
    auto candidate=gen->nether_watch_origin(site->x,site->y,site->z);
    if(candidate)locations[candidate->second]=candidate->first;
 }
 assert(locations[0]&&locations[1]);
 assert(!gen->nether_watch_origin(0,63,0));
 World_Settings st;st.seed=seed;st.generation_algorithm=6;st.dimension="nether";
 for(unsigned n=0;n<2;++n){
    const auto room=*locations[n];
    const auto posts=n?bastion:citadel;
    const auto p0=room+posts[0].offset,p1=room+posts[1].offset;
    const auto center=room+V{0,2,n?0:3};
    std::cout<<"Found "<<(n?"bastion":"citadel")<<" "<<room.x<<","<<room.y<<","<<room.z<<" posts "
             <<p0.x<<","<<p0.y<<","<<p0.z<<" and "<<p1.x<<","<<p1.y<<","<<p1.z<<'\n';
    const auto path=dst/(n?"bastion":"citadel");std::filesystem::create_directories(path);
    World_File file(path/"nether.json");assert(file.save(st));
    std::string saved;
    for(int reopen=0;reopen<2;++reopen){
        Chunk_Manager world(2,false);world.set_world_generator(gen);world.set_world_storage(file,gen->get_storage_key());world.set_vertical_radius(1);
        load(world,p0);load(world,p1);load(world,center);
        for(auto p:{p0,p1}){
            assert(world.get_block_world(p.x,p.y-1,p.z)==Nether_Watch::floor(n));
            assert(world.get_block_world(p.x,p.y,p.z)==B::Air);
            assert(world.get_block_world(p.x,p.y+1,p.z)==B::Air);
        }
        if(!n){
            // The new habitat role must still use normal pursuit, collision
            // and home-return behavior without requiring the full mob manager.
            Hostile_Mob creature(K::Emberback,"return",feet(p0)+glm::vec3(0,0,4),2,false);
            creature.set_watch_post(feet(p0));Hostile_Context c;
            c.player_seen=true;c.player_position=feet(p0)+glm::vec3(50,0,4);
            for(int i=0;i<65;++i){const auto r=creature.update(.05f,world,c);assert(!r.player_damage);}
            assert(glm::distance(creature.get_position(),feet(p0))<2.f);
        }
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        if(reopen){std::istringstream in(saved);mobs.load_wild(in);}
        Mob_Player_View view;view.position=glm::vec3(center)+glm::vec3(.5f,.02f,.5f);
        view.survival=true;view.overworld=false;view.visibility_factor=.05f;
        for(int i=0;i<85;++i)mobs.update_tick(.05f,view,world,drops);
        const auto e=match(mobs,K::Emberback,feet(p0)),r=match(mobs,K::EchoWailer,feet(p1));
        assert(e.size()==1&&r.size()==1);
        if(!reopen){std::ostringstream text;mobs.save_wild(text);saved=text.str();assert(world.save_all());continue;}
        if(n)continue;
        const auto pos=e.front().position;
        const auto eye=pos+glm::vec3(0,.90f,2.6f),dir=glm::vec3(0,0,-1);
        assert(mobs.aim(eye,dir,4.f)>=0.f);
        Mob_Interact_Input in;in.left_click=true;in.block_targets_entity=true;in.survival=true;in.eye=eye;in.look_dir=dir;in.projectile_damage=200.f;in.player=view;in.player.position=eye;in.world=&world;
        mobs.interact(in,drops);
        const auto guess=match(mobs,K::Emberback,feet(p0));assert(guess.empty());
        const auto ember=std::find_if(drops.get_items().begin(),drops.get_items().end(),[](const auto& item){return item.stack.type==B::Nether_Ember;});
        assert(ember!=drops.get_items().end()&&ember->stack.count>=1&&ember->stack.count<=2);
        for(int tick=0;tick<120;++tick)mobs.update_tick(.05f,view,world,drops);
        assert(match(mobs,K::Emberback,feet(p0)).empty());
        auto table=Block_Entity::make(Block_Entity_Type::Crafting_Table);Container_Session session;
        table.slots[0]={B::Nether_Ember,1};session.open(table);const auto salt=session.peek_crafting_output();
        assert(salt.type==B::Cinder_Salt&&salt.count==4);
        using namespace Block_Entity_Slots;
        auto station=Block_Entity::make(Block_Entity_Type::Infusion_Station);
        station.slots[infusion_reagent]={B::Nether_Ember,1};station.slots[infusion_fuel]=salt;
        for(auto slot:infusion_vessels)station.slots[slot]={B::Water_Flask,1};
        assert(!Infusion::tick(station,.05f)&&Infusion::tick(station,20.f));
        for(auto slot:infusion_vessels)assert(station.slots[slot].type==B::Alchemy_Base);
    }
 }
 std::cout<<"PASS natural citadel and bastion positions, existing guards rebind after save/reload, Emberback returns when player retreats, combat Ember drop and restock gate, crafting Cinder Salt and actual three-flask brewing.\n";
}
