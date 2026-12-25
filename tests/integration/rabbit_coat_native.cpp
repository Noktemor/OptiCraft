#include "mobs/Fauna_Spawn_Rules.h"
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
    ck(Fauna::fauna_biome(K::Rabbit,Biome_Id::Desert)&&Fauna::fauna_biome(K::Rabbit,Biome_Id::Tundra)&&Fauna::fauna_biome(K::Rabbit,Biome_Id::Snowy_Taiga),"new natural habitats");
    ck(!Fauna::fauna_biome(K::Cat,Biome_Id::Desert),"other species unchanged");
    std::mt19937 rng(31337);unsigned temperate[6]{},cold[6]{},dry[6]{};
    for(int i=0;i<10000;++i){++temperate[Rabbit_Coat::sample(Rabbit_Coat::Climate::Temperate,rng)];++cold[Rabbit_Coat::sample(Rabbit_Coat::Climate::Cold,rng)];++dry[Rabbit_Coat::sample(Rabbit_Coat::Climate::Dry,rng)];}
    ck(cold[1]+cold[5]==10000&&cold[1]>7000&&dry[4]+dry[2]==10000&&dry[4]>7000,"real climate distribution");
    ck(temperate[0]+temperate[2]+temperate[3]+temperate[5]==10000,"temperate variants");
    unsigned inherited=0;for(int i=0;i<10000;++i){auto coat=Rabbit_Coat::inherit(1,4,Rabbit_Coat::Climate::Temperate,rng);inherited+=coat==1||coat==4;}ck(inherited>9300&&inherited<9800,"parent coat inheritance");
    glm::vec3 lo{},hi{};
    for(unsigned coat=0;coat<Rabbit_Coat::count;++coat){
        Mob model;ck(model.load(Rabbit_Coat::model(coat))&&model.has_skeleton()&&model.has_animation("Idle"),"actual variant GLB");
        glm::vec3 a,b;ck(model.get_local_bounds(a,b),"bounds");
        if(!coat){lo=a;hi=b;}else ck(a==lo&&b==hi,"identical model bounds");
    }
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"root");
    World_File f(root/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.dimension="superflat";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    c.set(20,8,20,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"floor");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(12,7,12);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,0,0),"resident");
    Mobs_Update m;Dropped_Item_Manager drops;Mob_Player_View p;p.position={10.5f,7,12.5f};p.overworld=true;p.survival=true;
    std::ostringstream seed;seed<<Wild_Mob_Save::v17_magic<<'\n';
    for(unsigned i=0;i<Rabbit_Coat::count;++i){Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Fauna;r.kind=unsigned(K::Rabbit);r.position={5.5f+float(i)*2.f,7.f,10.5f};r.hp=5;r.rabbit_coat=uint8_t(i);r.custom_name="Rabbit "+std::to_string(i);Wild_Mob_Save::write(seed,r,17);}
    ck(bool(seed),"valid six wild coats");std::istringstream in(seed.str());m.load_wild(in);
    for(int i=0;i<5;++i)m.update_tick(.05f,p,w,drops);p.overworld=false;
    std::ostringstream save;m.save_wild(save);ck(save.str().starts_with(Wild_Mob_Save::v17_magic),"new schema");
    std::istringstream read(save.str());Wild_Mob_Save::Store store;store.load(read);unsigned mask=0;
    store.each([&](const auto&r){if(r.group==Wild_Mob_Save::Group::Fauna&&r.kind==unsigned(K::Rabbit)){
        ck(r.custom_name=="Rabbit "+std::to_string(r.rabbit_coat),"exact saved coat per actor");mask|=1u<<r.rabbit_coat;}});
    ck(mask==63,"all six distinct persisted");
    Wild_Mob_Save::Record bad;bad.group=Wild_Mob_Save::Group::Fauna;bad.kind=unsigned(K::Cat);bad.position={10,7,10};bad.hp=5;bad.rabbit_coat=3;ck(!Wild_Mob_Save::valid(bad),"coat restricted to rabbits");
    // Real breeding of two same-colored rabbits: one untamed baby with validated inherited coat.
    Mobs_Update pair;std::ostringstream parents;parents<<Wild_Mob_Save::v17_magic<<'\n';
    for(int n=0;n<2;++n){Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Fauna;r.kind=unsigned(K::Rabbit);r.position={10.5f+float(n)*2,7.f,10.5f};r.hp=5;r.rabbit_coat=3;r.pet.love=Pets::love_ticks;Wild_Mob_Save::write(parents,r,17);}
    std::istringstream parent_in(parents.str());pair.load_wild(parent_in);p.overworld=true;for(int i=0;i<5;++i)pair.update_tick(.05f,p,w,drops);p.overworld=false;
    std::ostringstream birth;pair.save_wild(birth);std::istringstream read_birth(birth.str());Wild_Mob_Save::Store babies;babies.load(read_birth);unsigned adults=0,child=0;
    babies.each([&](const auto&r){if(r.group==Wild_Mob_Save::Group::Fauna&&r.kind==unsigned(K::Rabbit)){if(r.pet.baby){++child;ck(Rabbit_Coat::valid(r.rabbit_coat),"valid inherited child");}else {++adults;ck(r.rabbit_coat==3,"parent unchanged");}}});
    ck(adults==2&&child==1,"one real colored baby");
    std::cout<<"PASS six GLBs, exact geometry, 30000 climate samples, 10000 inheritance rolls, persisted coats and one real newborn\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
