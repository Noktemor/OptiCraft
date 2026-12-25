#include "mobs/Mobs_Update.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Water_Splash.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/chunks/Chunk.h"
#include <filesystem>
#include <fstream>
#include <chrono>
#include <thread>
#include <sstream>
#include <iostream>
#include <stdexcept>
using K=Hostile_Kind;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Wild_Mob_Save::Record record(const Mobs_Update& owner,K k){
    std::ostringstream out;owner.save_wild(out);std::istringstream in(out.str());std::string line;
    ck(bool(std::getline(in,line))&&line==Wild_Mob_Save::v9_magic,"save magic");
    while(std::getline(in,line)){std::istringstream row(line);Wild_Mob_Save::Record r;ck(Wild_Mob_Save::read(row,r,9),"record");if(r.group==Wild_Mob_Save::Group::Hostile&&r.kind==unsigned(k))return r;}
    throw std::runtime_error("missing actor");
}

static void live_scene(const std::filesystem::path& root,bool verify){
    using B=Block_Types;namespace W=Wild_Mob_Save;
    World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Nether);g->set_generation_algorithm(9);g->set_hydrology_revision(2);auto key=g->get_storage_key();
    if(verify){
        std::ifstream in(root/"wild_mobs_nether.txt");ck(bool(in),"saved wild mobs");W::Store store;store.load(in);unsigned count=0;
        store.each([&](const W::Record& r){
            if(r.custom_name=="Exposed Emberback"){ck(r.hp==9.f,"exposed damage");++count;}
            if(r.custom_name=="Sheltered Emberback"||r.custom_name=="Basalt control"||r.custom_name=="Far Emberback"){ck(r.hp==10.f,"control health");++count;}
            std::cout<<r.custom_name<<" hp "<<r.hp<<" pos "<<r.position.x<<","<<r.position.y<<","<<r.position.z<<"\n";
        });ck(count==4,"four exact records");
    }else{
        ck(std::filesystem::create_directories(root),"fresh world");
        World_Settings s;s.name="Thermal flask";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="nether";s.game_mode="creative";s.difficulty=1;s.has_player_position=true;s.player_x=11.5f;s.player_y=17.f;s.player_z=14.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
        Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=16;++y)c.set(x,y,z,B::Stone);
        for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=17;y<32;++y)if(x==0||x==31||z==0||z==31||y==31)c.set(x,y,z,B::Stone);
        // Projectile corridor along X; stone, not entity position, controls occlusion.
        for(int x=15;x<=18;++x)for(int y=17;y<=20;++y){
            c.set(x,y,8,B::Stone);c.set(x,y,12,B::Stone);
        }
        for(int y=17;y<=20;++y)for(int z=8;z<=12;++z)c.set(18,y,z,B::Stone);
        // Confine otherwise unpowered AI to separate cells.
        for(auto pos:{glm::ivec2(20,10),glm::ivec2(16,14),glm::ivec2(25,24)}){int cx=pos.x,cz=pos.y;
            for(int x=cx-2;x<=cx+2;++x)for(int z=cz-2;z<=cz+2;++z)for(int y=17;y<=20;++y)
                if(std::abs(x-cx)==2||std::abs(z-cz)==2)c.set(x,y,z,B::Stone);
        }
        ck(f.save_chunk(0,0,0,key,c)&&f.flush_chunks(key),"section");
        std::ofstream out(root/"wild_mobs_nether.txt");out<<W::magic<<'\n';
        auto actor=[&](K k,V pos,const char* name){W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(k);r.hp=10.f;r.position=pos;r.custom_name=name;W::write(out,r);};
        actor(K::Emberback,{16.5f,17.f,10.5f},"Exposed Emberback");
        actor(K::Emberback,{20.5f,17.f,10.5f},"Sheltered Emberback");
        actor(K::BasaltHopper,{16.5f,17.f,14.5f},"Basalt control");
        actor(K::Emberback,{25.5f,17.f,24.5f},"Far Emberback");
        ck(bool(out),"seed actors");out.close();std::ifstream check(root/"wild_mobs_nether.txt");W::Store check_store;check_store.load(check,W::valid_equipment);unsigned rc=0;check_store.each([&](const auto&){++rc;});ck(rc==4,"four admitted actors");
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(13,17,10);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(verify){
        auto* e=w.get_block_entity(14,18,10);ck(e&&e->slots[0].is_empty(),"one flask consumed");
    }else{
        ck(w.set_block_world(14,18,10,B::Copper_Dispenser,1),"dispenser");
        auto* e=w.get_block_entity(14,18,10);ck(e,"entity");e->slots[0]={Water_Splash::item,1};ck(w.save_all(),"dispenser saved");
    }
    std::cout<<"PASS "<<(verify?"actual damage and controls":"seed")<<" scene\n";
}
int main(int argc,char** argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    if(argc==3){live_scene(argv[2],std::string(argv[1])=="verify");return 0;}
    const auto clear=[](V,V){return true;};const auto blocked=[](V,V){return false;};
    for(K kind:{K::Emberback,K::BasaltHopper,K::Zombie,K::Skeleton,K::BloodrootFang,K::AzurePhantom,K::EchoWailer}){
        Mobs_Update m;m.set_hostiles_enabled(true);Dropped_Item_Manager drops;
        ck(m.summon_enemy(kind,1,{16,7,16})==1,"summon");const auto r=record(m,kind);const V at=r.position+V(0,.5f,0);
        ck(m.splash_water_damage(at,blocked,drops)==0,"occluded");
        ck(m.splash_water_damage(at+V(5,0,0),clear,drops)==0,"distant");
        ck(record(m,kind).hp==r.hp,"no control damage");
        const bool susceptible=kind==K::Emberback;
        ck(m.splash_water_damage(at,clear,drops)==unsigned(susceptible),"affected species");
        ck(record(m,kind).hp==r.hp-(susceptible?1.f:0.f),"exact health");
    }
    std::cout<<"PASS seven species, exact water damage, occlusion and radius controls.\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
