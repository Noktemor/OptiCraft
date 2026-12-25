#include "mobs/village/Village_System.h"
#include "mobs/Fauna_Egg_Items.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <set>
using B=Block_Types;using namespace std::chrono_literals;namespace E=Fauna_Egg_Items;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void residents(const Village_System& v,unsigned n){
    std::istringstream in(v.serialize());std::string line;std::set<unsigned> ids;
    while(std::getline(in,line))if(line.starts_with("R ")){
        std::istringstream row(line.substr(2));unsigned id,prof;float x,y,z,age,hp;int hx,hy,hz,home,jx,jy,jz,job;
        ck(bool(row>>id>>x>>y>>z>>prof>>hx>>hy>>hz>>home>>jx>>jy>>jz>>job>>age>>hp),"parse resident");
        ck(prof==0&&age>=600&&hp==20&&ids.insert(id).second,"adult unemployed unique healthy");
    }
    ck(ids.size()==n,"exact count");
}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    auto atlas=Atlas_Registry::get_instance().get_atlas("blocks_main");ck(atlas,"atlas");
    glm::vec4 uv;ck(get_block_props(E::villager).is_item&&atlas->get_sprite_pixel_rect("oc_villager_spawn_egg",uv)&&uv.z==16&&uv.w==16,"registry and sprite");
    ck(Localization::get().set_language("ru")&&tr("item.villager_spawn_egg")=="Яйцо призыва жителя","Russian");
    ck(Localization::get().set_language("en")&&tr("item.villager_spawn_egg")=="Villager Spawn Egg","English");
    Inventory creative;creative.set_mode(Game_Mode::Creative);creative.set_creative_category(5);bool found=false;
    for(size_t pg=0;pg<creative.get_page_count();++pg){for(size_t i=0;i<Inventory::k_palette_slots;++i)found|=creative.get_palette_slot(i).type==E::villager;creative.next_page();}ck(found,"creative palette");
    const std::string mode=argc==2?"native":argv[1];const std::filesystem::path root=argv[argc-1];
    const bool verify=mode=="verify";
    if(!verify)ck(std::filesystem::create_directory(root),"fresh world");
    World_File file(root/"world.json");World_Settings s;s.name="Villager eggs";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=8.5f;s.player_y=705;s.player_z=12.5f;
    if(verify)ck(file.load(s),"saved settings");else ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    if(!verify){Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        b.set(15,1,15,B::Stone);
        ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"fixture");}
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,key);w.set_texture_atlas(*atlas);w.set_load_radius(1);w.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(8.5f,705,12.5f);std::this_thread::sleep_for(8ms);}
    ck(w.is_chunk_loaded(0,22,0),"resident");
    if(verify){
        auto slot=[&](int z){auto* e=w.get_block_entity(14,705,z);ck(e,"machine");return e->slots[0];};
        ck(slot(10).is_empty()&&slot(19).is_empty()&&slot(15).type==E::villager&&slot(15).count==1,"successful and failed machines");
        std::ifstream in(root/"villagers.txt");ck(bool(in),"saved residents");Village_System v;v.deserialize(std::string(std::istreambuf_iterator<char>(in),{}));residents(v,2);
        std::ifstream drops(root/"dropped_items.txt");Dropped_Item_Manager d;ck(bool(drops)&&d.load(drops),"saved drops");int count=0;for(auto& a:d.get_items())if(a.stack.type==E::villager)count+=a.stack.count;
        ck(count==1,"dropper exactly one item");std::cout<<"PASS saved two adults, blocked intact, dropper exact.\n";return 0;
    }
    if(mode=="seed"){
        for(int z:{10,15,19}){ck(w.set_block_world(14,705,z,z==19?B::Copper_Dropper:B::Copper_Dispenser,1),"machine");auto* e=w.get_block_entity(14,705,z);ck(e,"owner");e->slots[0]={E::villager,1};}
        ck(w.save_all(),"saved machines");std::cout<<"PASS seeded three machines.\n";return 0;
    }
    Village_System v;ck(v.spawn_egg_resident({8.5f,705,8.5f},w),"actual spawn");
    ck(!v.spawn_egg_resident({8.5f,705,8.5f},w)&&!v.spawn_egg_resident({15.5f,705,15.5f},w)&&!v.spawn_egg_resident({11.5f,708,8.5f},w)&&!v.spawn_egg_resident({2048.5f,705,2048.5f},w),"no overlap, wall, air, unloaded");
    residents(v,1);ck(v.serialize().starts_with("VILLAGE_1 2\n"),"failed admission preserves ID");Village_System exhausted;exhausted.deserialize("VILLAGE_1 18446744073709551615\n");ck(!exhausted.spawn_egg_resident({12.5f,705,8.5f},w),"exhausted ID rejected");residents(exhausted,0);ck(v.spawn_egg_resident({12.5f,705,8.5f},w),"second spawn");residents(v,2);
    Village_System restore;restore.deserialize(v.serialize());residents(restore,2);ck(restore.serialize()==v.serialize(),"exact save");
    std::cout<<"PASS actual Creative egg/mob owner, invalid controls, exact adult save.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
