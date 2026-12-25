#include "mobs/Whistler_Mimic.h"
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
    ck(Whistler_Mimic::voice(Hostile_Kind::Skeleton)==Audio::Sound::Skeleton&&Whistler_Mimic::voice(Hostile_Kind::Zombie)==Audio::Sound::Hostile&&Whistler_Mimic::voice(Hostile_Kind::Witch)==Audio::Sound::Witch,"existing voices");
    ck(!Whistler_Mimic::voice(Hostile_Kind::StormOmen),"unsupported voice omitted");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"root");
    World_File f(root/"world.json");World_Settings s;s.seed=31337;s.generation_algorithm=9;s.dimension="superflat";ck(f.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    c.set(20,8,20,B::Stone);
    ck(f.save_chunk(0,0,0,g->get_storage_key(),c)&&f.flush_chunks(g->get_storage_key()),"floor");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(f,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(12,7,12);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,0,0),"resident");
    Mobs_Update m;Dropped_Item_Manager drops;
    Pet_Save::Record pet;pet.kind=K::CrestedWhistler;pet.position={10.5f,7,10.5f};pet.health=6;pet.state.tamed=true;pet.state.sitting=true;
    std::ostringstream owned;owned<<Pet_Save::magic<<'\n';Pet_Save::write(owned,pet);std::istringstream in(owned.str());ck(m.load_pets(in),"bird owner");
    Mob_Player_View p;p.position={10.5f,7.f,13.f};p.survival=true;p.overworld=false;p.night=true;p.sky_brightness=0;
    auto mimic=[&](const Mob_Result& r){unsigned count=0;for(unsigned j=0;j<r.audio_count;++j)if(r.audio[j].pitch==Whistler_Mimic::pitch){
        ck(r.audio[j].sound==Audio::Sound::Skeleton&&r.audio[j].gain==Whistler_Mimic::gain&&glm::distance(r.audio[j].position,pet.position)<1.f,"actual mimic at bird, high pitch");
        ++count;
    }return count;};
    for(int i=0;i<170;++i)ck(!mimic(m.update_tick(.05f,p,w,drops)),"silence without hostile");
    m.set_hostiles_enabled(true);ck(m.spawn_from_egg(B::Skeleton_Spawn_Egg,{17.5f,7,10.5f},w),"skeleton");
    unsigned count=0;int first=-1;
    for(int i=0;i<180;++i){auto n=mimic(m.update_tick(.05f,p,w,drops));if(n&&first<0)first=i;count+=n;}
    ck(count>=1&&count<=3&&first>=0,"bounded periodic mimic");
    m.set_hostiles_enabled(false);
    for(int i=0;i<170;++i)ck(!mimic(m.update_tick(.05f,p,w,drops)),"no fake nearby monster after removal");
    std::ostringstream save;m.save_pets(save);std::istringstream row(save.str());std::string header,line;std::getline(row,header);std::getline(row,line);std::istringstream state(line);Pet_Save::Record kept;ck(Pet_Save::read(state,kept)&&kept.kind==pet.kind&&kept.state.sitting&&kept.health==6,"ordinary ownership unchanged");
    std::cout<<"PASS real nearby skeleton mimic, "<<count<<" emitted cues, source position, high pitch and no phantom cues\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
