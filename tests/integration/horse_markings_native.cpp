#include "entities/animals/Equine_Coat.h"
#include "mobs/Horse_Save.h"
#include "mobs/Owned_Animal_Save.h"
#include "mobs/Fauna_Egg_Items.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <iostream>
using B=Block_Types;using K=Aquatic::Kind;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static std::vector<Wild_Mob_Save::Record> llamas(Mobs_Update& m){
    std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());Wild_Mob_Save::Store store;store.load(in);
    std::vector<Wild_Mob_Save::Record> r;store.each([&](const auto&a){if(a.group==Wild_Mob_Save::Group::Fauna&&a.kind==unsigned(K::Llama))r.push_back(a);});return r;
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    std::mt19937 rng(31337);unsigned distribution[35]{};
    for(int i=0;i<35000;++i)++distribution[Equine_Coat::sample(rng)];
    for(auto n:distribution)ck(n>780&&n<1220,"all marking/base combinations");
    const auto pa=Equine_Coat::variant(1,2),pb=Equine_Coat::variant(4,3);
    unsigned base_inherited=0,mark_inherited=0,mixed=0;
    for(int i=0;i<10000;++i){const auto id=Equine_Coat::inherit(pa,pb,rng);const auto base=Equine_Coat::base(id),mark=Equine_Coat::marking(id);base_inherited+=base==1||base==4;mark_inherited+=mark==2||mark==3;mixed+=(base==1&&mark==3)||(base==4&&mark==2);}
    ck(base_inherited>8700&&base_inherited<9400&&mark_inherited>8800&&mark_inherited<9500&&mixed>3000,"independent parent inheritance");
    glm::vec3 lo{},hi{};
    for(unsigned coat=0;coat<Equine_Coat::count;++coat){
        Mob model;ck(model.load(Equine_Coat::model(coat))&&model.has_skeleton()&&model.has_animation("Idle"),"variant GLB");
        glm::vec3 a,b;ck(model.get_local_bounds(a,b),"bounds");if(!coat){lo=a;hi=b;}else ck(a==lo&&b==hi,"identical horse bounds");
        Horse_Save::Record r;r.position={10.5f,7,10.5f};r.hp=Config::horse_max_health;r.coat=uint8_t(coat);r.custom_name="Horse "+std::to_string(coat);r.armor=Horse_Barding::iron;r.leash={Animal_Lead::Mode::Held,true,{}};
        std::ostringstream o;Horse_Save::write(o,r);std::istringstream i(o.str());Horse_Save::Record q;ck(Horse_Save::read(i,q)&&q.coat==r.coat&&q.armor==r.armor&&q.leash.paid==r.leash.paid,"owned coat+equipment exact");
        Wild_Mob_Save::Record w;w.group=Wild_Mob_Save::Group::Horse;w.kind=unsigned(Equine::Kind::Horse);w.hp=Config::horse_max_health;w.position=r.position;w.horse_coat=uint8_t(coat);
        std::ostringstream wo;Wild_Mob_Save::write(wo,w,18);std::istringstream wi(wo.str());Wild_Mob_Save::Record wr;ck(Wild_Mob_Save::read(wi,wr,18)&&wr.horse_coat==w.horse_coat,"wild variant row");
    }
    Horse_Save::Record invalid;invalid.hp=20;invalid.donkey=true;invalid.coat=20;ck(!Horse_Save::armor_state(invalid),"no horse marking on donkey");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"root");
    World_File f(root/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.dimension="superflat";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    c.set(20,8,20,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"floor");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(12,7,12);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,0,0),"resident");
    Mobs_Update m;Dropped_Item_Manager drops;Mob_Player_View p;p.position={13.5f,7,15.5f};p.overworld=true;p.survival=true;
    std::ostringstream seed;seed<<Wild_Mob_Save::v18_magic<<'\n';
    for(unsigned i=0;i<Equine_Coat::marking_count;++i){Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Horse;r.kind=unsigned(Equine::Kind::Horse);r.position={4.5f+float(i)*3.f,7.f,10.5f};r.hp=Config::horse_max_health;r.horse_coat=Equine_Coat::variant(3,uint8_t(i));r.custom_name="Horse "+std::to_string(r.horse_coat);Wild_Mob_Save::write(seed,r,18);}
    ck(bool(seed),"seven wild coats");std::istringstream in(seed.str());m.load_wild(in);
    for(int i=0;i<5;++i)m.update_tick(.05f,p,w,drops);p.overworld=false;
    std::ostringstream save;m.save_wild(save);ck(save.str().starts_with(Wild_Mob_Save::v18_magic),"wild v18");
    std::istringstream read(save.str());Wild_Mob_Save::Store store;store.load(read);unsigned mask=0;
    store.each([&](const auto&r){if(r.group==Wild_Mob_Save::Group::Horse){ck(r.custom_name=="Horse "+std::to_string(r.horse_coat),"exact saved coat identity");mask|=1u<<Equine_Coat::marking(r.horse_coat);}});
    ck(mask==31,"all five markings persisted");
    Mobs_Update eggs;
    ck(eggs.spawn_from_egg(B::Horse_Spawn_Egg,{7.5f,7.f,14.5f},w)&&
       eggs.spawn_from_egg(B::Pack_Donkey_Spawn_Egg,{10.5f,7.f,14.5f},w),"actual equine eggs");
    std::ostringstream egg_save;eggs.save_wild(egg_save);ck(egg_save.str().starts_with(Wild_Mob_Save::v20_magic),"egg athletics stored");
    std::istringstream egg_input(egg_save.str());Wild_Mob_Save::Store egg_records;egg_records.load(egg_input);
    unsigned count_eggs=0;egg_records.each([&](const auto&r){
        if(r.group!=Wild_Mob_Save::Group::Horse)return;
        ++count_eggs;ck(r.horse_jump>0&&r.horse_jump<=5&&r.horse_attributes>0&&
            Equine_Attribute_Profile::valid(r.horse_attributes)&&
            r.hp==Equine_Attribute_Profile::maximum_health(Config::horse_max_health,r.horse_attributes),"real egg traits and full health");
    });ck(count_eggs==2,"two egg-spawned profiles");
    Mobs_Update pair;std::ostringstream parents;parents<<Pet_Save::magic<<'\n';
    for(int n=0;n<2;++n){Horse_Save::Record r;r.position={10.5f+float(n)*1.3f,7.f,10.5f};r.hp=Config::horse_max_health;r.breeding.love_left=Config::animal_love_seconds;r.last=B::Golden_Carrot;r.coat=n?pb:pa;r.jump_grade=n?5:1;r.attributes=Equine_Attribute_Profile::pack(n?5:1,n?1:5);r.hp=Equine_Attribute_Profile::maximum_health(Config::horse_max_health,r.attributes);r.custom_name="Parent "+std::to_string(n);Horse_Save::write(parents,r);}
    std::istringstream parent_in(parents.str());ck(pair.load_pets(parent_in),"actual two tamed parents");
    for(int i=0;i<4;++i)pair.update_tick(.05f,p,w,drops);
    std::ostringstream birth;pair.save_wild(birth);std::istringstream child_in(birth.str());Wild_Mob_Save::Store foals;foals.load(child_in);unsigned child=0;
    foals.each([&](const auto&r){if(r.group==Wild_Mob_Save::Group::Horse){++child;ck(r.breeding.is_baby()&&Equine_Coat::valid(r.horse_coat)&&r.horse_jump>=2&&r.horse_jump<=4&&Equine_Attribute_Profile::speed_grade(r.horse_attributes)>=2&&Equine_Attribute_Profile::speed_grade(r.horse_attributes)<=4&&Equine_Attribute_Profile::health_grade(r.horse_attributes)>=2&&Equine_Attribute_Profile::health_grade(r.horse_attributes)<=4&&r.hp==Equine_Attribute_Profile::maximum_health(Config::horse_max_health,r.horse_attributes),"one inherited wild foal with three traits");}});
    ck(child==1&&birth.str().starts_with(Wild_Mob_Save::v20_magic),"one actual foal with v20 profiles");
    std::ostringstream owned;pair.save_pets(owned);std::istringstream own(owned.str());unsigned count=0;ck(Owned_Animal_Save::read_all(own,[](auto const&){},[&](const Horse_Save::Record&r){++count;ck((r.coat==pa||r.coat==pb)&&(r.jump_grade==1||r.jump_grade==5)&&r.attributes==Equine_Attribute_Profile::pack(r.jump_grade,6-r.jump_grade),"parent traits unchanged");}),"parents saved");ck(count==2,"exact two tame parents");
    std::cout<<"PASS 35 original combinations, 35000 distribution and 10000 independent inheritance samples, exact wild/tamed persistence, equipment and real foal\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
