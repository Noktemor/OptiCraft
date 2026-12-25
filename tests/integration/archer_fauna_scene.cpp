#include "entities/items/Dropped_Item.h"
#include "entities/hostile/Hostile_Mob.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Fauna_Egg_Items.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/transport/Row_Boats.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using K=Hostile_Kind;using A=Aquatic::Kind;namespace W=Wild_Mob_Save;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr float y=705.f;
static constexpr glm::vec3 source_pos{8.5f,y,8.5f},fauna_pos{14.5f,y,8.5f},player{22.5f,y,8.5f};
static std::optional<W::Record> fauna(const Mobs_Update& m){
    std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());W::Store store;store.load(in);
    std::optional<W::Record> result;store.each([&](const auto&r){if(r.group==W::Group::Fauna)result=r;});return result;
}
static void native(Chunk_Manager& w){
    const std::pair<B,A> cases[]{{Fauna_Egg_Items::wolf,A::Wolf},{Fauna_Egg_Items::ocelot,A::Ocelot},{Fauna_Egg_Items::rabbit,A::Rabbit},{Fauna_Egg_Items::squid,A::Squid},{B::Bat_Spawn_Egg,A::Bat},{B::Crested_Whistler_Spawn_Egg,A::CrestedWhistler},{Fauna_Egg_Items::llama,A::Llama}};
    for(auto [egg,k]:cases)for(int mode=0;mode<3;++mode){
        if(k==A::Squid)ck(w.set_block_world(14,int(y),8,B::Water),"water habitat");
        Mobs_Update mobs;mobs.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        ck(mobs.spawn_from_egg(B::Skeleton_Spawn_Egg,source_pos,w)&&mobs.spawn_from_egg(egg,fauna_pos,w),"real source and fauna");
        auto before=fauna(mobs);ck(before&&before->kind==unsigned(k),"saved real fauna");
        const auto source=mobs.trace_archer_arrow(source_pos+glm::vec3(-2,.8f,0),{1,0,0},3.5f,0);
        ck(source.target&&source.domain==Archer_Target_Domain::Hostile,"source identity");
        const float height=Aquatic::get(k).height;
        glm::vec3 origin{};Archer_Arrow_Hit target;
        for(float ratio:{.55f,.35f,.75f,.20f,.9f}){
            origin=fauna_pos+glm::vec3(-1.6f,height*ratio,0);
            target=mobs.trace_archer_arrow(origin,{1,0,0},3.f,source.target);
            if(target.target&&target.domain==Archer_Target_Domain::Animal)break;
        }
        ck(target.target&&target.domain==Archer_Target_Domain::Animal,"real fauna model intercept");
        Dropped_Item_Manager flight;
        // Short physical path still has gravity and water drag.
        ck(flight.spawn_thrown({B::Arrow,1},origin,{24,.65f,0},true,4,false,false,Rime_Archer::Arrow_Mark::None,Arrow_Recovery::Normal,Ember_Arrow::Shot::None,false,source.target),"physical archer arrow");
        std::optional<Thrown_Hit> hit;
        for(int n=0;n<25&&!hit;++n){flight.update(.025f,w,player,1.8f,nullptr,{},[&](glm::vec3 o,glm::vec3 d,float reach,uint64_t id){return mobs.trace_archer_arrow(o,d,reach,id);});auto hits=flight.take_thrown_hits();if(!hits.empty()){ck(hits.size()==1,"one contact");hit=hits.front();}}
        ck(hit&&hit->entity&&!hit->hostile&&hit->archer_domain==Archer_Target_Domain::Animal&&hit->archer_target==target.target,"actual physical tagged hit");
        const float dmg=mode==0?1.f:100.f;
        ck(mobs.damage_archer_animal(hit->archer_target,dmg,hit->segment_start,drops,w,mode!=2),"exact damage");
        if(mode==0){ck(fauna(mobs)&&fauna(mobs)->hp==before->hp-1&&drops.get_items().empty(),"nonlethal health");
            ck(!mobs.damage_archer_animal(target.target,1,origin,drops,w,true),"original hit immunity");}
        else{
            ck(!fauna(mobs),"dead no ordinary record");
            if(mode==2)ck(drops.get_items().empty(),"no fresh loot when mobLoot false");
            for(auto& item:drops.get_items())ck(item.experience==0,"no player XP");
            const auto n=drops.get_items().size();ck(!mobs.damage_archer_animal(target.target,100,origin,drops,w,true)&&drops.get_items().size()==n,"no repeated payout");
        }
        if(k==A::Squid)ck(w.set_block_world(14,int(y),8,B::Air),"remove water fixture");
        std::cout<<"PASS fauna "<<unsigned(k)<<" mode "<<mode<<" actual collision and damage ownership.\n";
    }
}
int main(int argc,char**argv)try{
    ck(argc==3,"mode path");ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=fs::path(argv[2]);const std::string mode=argv[1];
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    if(mode=="verify"){
        World_Settings s;ck(f.load(s)&&s.player_vitals&&s.player_vitals->health==20,"player untouched");
        std::ifstream in(root/"wild_mobs.txt");W::Store store;store.load(in);bool found=false;
        store.each([&](const auto&r){if(r.custom_name=="Llama"){ck(r.hp==16&&r.leash.mode==Animal_Lead::Mode::Fence&&r.leash.paid&&r.llama_strength==3,"exact HP and lead and strength");found=true;}});
        ck(found,"same llama alive and saved");std::cout<<"PASS actual llama20->16, paid lead, strength and player20 unchanged.\n";return 0;
    }
    ck(fs::create_directories(root),"fresh fixture");
    World_Settings s;s.name="Archer fauna";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";
    s.game_mode="survival";s.difficulty=1;s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.day_time=.75f;
    s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Natural_Regeneration,false);
    s.player_vitals=Player_Vitals::State{20,18,0,0,0,0,0};ck(f.save(s),"settings");
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    if(mode=="seed"){
        for(int x=10;x<=12;++x)for(int z=7;z<=10;++z)b.set(x,1,z,B::Stone);
        b.set(12,2,9,B(265)); // Birch Fence, existing registry
        const auto a=source_pos+glm::vec3(0,.18f,0);
        std::ofstream boats(root/"row_boats.txt");boats<<"OPTICRAFT_ROW_BOATS 3\n1 2\n"<<a.x<<' '<<a.y<<' '<<a.z<<" 0 0 1\n";ck(bool(boats),"source seat");
        std::ofstream actors(root/"boat_animals.txt");actors<<"OC_BOAT_ANIMALS_1\n1 ";W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(K::Skeleton);r.tier=2;r.position=Row_Boats::resident_seat(a,0);r.hp=16;r.custom_name="Shooter";W::write(actors,r,14);ck(bool(actors),"source actor");
        std::ofstream wild(root/"wild_mobs.txt");wild<<W::v16_magic<<'\n';
        W::Record llama;llama.group=W::Group::Fauna;llama.kind=unsigned(A::Llama);llama.position={10.5f,y+1,8.5f};llama.hp=20;llama.custom_name="Llama";llama.llama_strength=3;llama.leash={Animal_Lead::Mode::Fence,true,{12,706,9}};
        ck(W::valid(llama),"llama row");W::write(wild,llama,16);ck(bool(wild),"llama saved");
    }
    ck(f.save_chunk(0,22,0,key,b)&&f.flush_chunks(key),"floor");
    if(mode=="seed")return 0;
    ck(mode=="native","native");
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,22,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,22,0),"resident");native(w);return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
