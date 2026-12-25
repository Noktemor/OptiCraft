#include "mobs/Mobs_Update.h"
#include "mobs/Fauna_Egg_Items.h"
#include "mobs/Wild_Mob_Save.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <set>
using B=Block_Types;using K=Aquatic::Kind;namespace E=Fauna_Egg_Items;namespace W=Wild_Mob_Save;using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    auto atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");ck(atlas,"atlas");
    const std::array<B,4> eggs={E::wolf,E::ocelot,E::rabbit,E::squid};
    const std::array<K,4> kinds={K::Wolf,K::Ocelot,K::Rabbit,K::Squid};
    const std::array<const char*,5> names={"wolf","ocelot","rabbit","squid","cow"};
    for(unsigned i=0;i<eggs.size();++i){
        const auto& props=get_block_props(eggs[i]);ck(props.is_item&&Mobs_Update::is_spawn_egg(eggs[i])&&props.name.find("Spawn Egg")!=std::string::npos,"real registry item");
    }
    for(auto name:names){glm::vec4 rect;ck(atlas->get_sprite_pixel_rect(std::string("oc_")+name+"_spawn_egg",rect)&&rect.z==16&&rect.w==16,"actual distinct sprite rect");}
    ck(get_block_props(B::Cow_Spawn_Egg).uv_top!=get_block_props(B::Horse_Spawn_Egg).uv_top,"cow and horse no longer share icon");
    ck(Localization::get().set_language("ru")&&tr("item.wolf_spawn_egg")=="Яйцо призыва волка"&&tr("item.squid_spawn_egg")=="Яйцо призыва спрута","compiled Russian");
    ck(Localization::get().set_language("en")&&tr("item.rabbit_spawn_egg")=="Rabbit Spawn Egg","compiled English");
    Inventory creative;creative.set_mode(Game_Mode::Creative);creative.set_creative_category(5);std::set<B> found;
    for(size_t page=0;page<creative.get_page_count();++page){
        for(size_t i=0;i<Inventory::k_palette_slots;++i)found.insert(creative.get_palette_slot(i).type);
        creative.next_page();
    }
    for(auto type:eggs)ck(found.contains(type),"actual Creative Mobs category");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"fresh world");
    World_File file(root/"world.json");World_Settings s;s.name="Fauna eggs";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    for(int x=20;x<=24;++x)for(int z=20;z<=24;++z)for(int y=1;y<=3;++y)b.set(x,y,z,B::Water);
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"fixture");
    Chunk_Manager chunks(1,false);chunks.set_world_generator(gen);chunks.set_world_storage(file,key);chunks.set_texture_atlas(*atlas);chunks.set_load_radius(1);chunks.set_vertical_radius(1);
    const auto stop=std::chrono::steady_clock::now()+30s;
    while(!chunks.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){chunks.update_player_position(15.5f,705,15.5f);std::this_thread::sleep_for(8ms);}
    ck(chunks.is_chunk_loaded(0,22,0)&&chunks.get_block_world(22,705,22)==B::Water,"resident pond");
    Mobs_Update mobs;
    const std::array<glm::vec3,4> feet={glm::vec3(8.5f,705,8.5f),glm::vec3(11.5f,705,8.5f),glm::vec3(14.5f,705,8.5f),glm::vec3(22.5f,706,22.5f)};
    for(unsigned i=0;i<eggs.size();++i)ck(mobs.spawn_from_egg(eggs[i],feet[i],chunks),"real fauna model spawn via egg owner");
    ck(!mobs.spawn_from_egg(E::wolf,feet[3],chunks)&&!mobs.spawn_from_egg(E::ocelot,feet[3],chunks)&&!mobs.spawn_from_egg(E::rabbit,feet[3],chunks),"land eggs reject pond");
    ck(!mobs.spawn_from_egg(E::squid,feet[0],chunks),"aquatic egg rejects dry ground");
    ck(!mobs.spawn_from_egg(E::wolf,{2048.5f,705,2048.5f},chunks),"no implicit chunk generation");
    std::ostringstream out;mobs.save_wild(out);std::istringstream in(out.str());W::Store store;store.load(in);ck(store.count()==4,"exactly four successful spawns");
    std::set<unsigned> actual;
    store.each([&](const auto&r){ck(r.group==W::Group::Fauna,"existing fauna owner");actual.insert(r.kind);});
    for(auto kind:kinds)ck(actual.contains(unsigned(kind)),"saved existing species ID");
    std::cout<<"PASS four Creative egg items, distinct cow icon and translations, exact wild spawns and habitat gates.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
