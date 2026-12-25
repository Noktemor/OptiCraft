#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/hostile/Hostile_Mob.h"
#include "entities/items/Dropped_Item.h"
#include "world/crafting/Hay_Bale.h"
#include "physics/Web_Contact.h"
#include "entities/animals/Passive_Animal.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];
    if(argc==3){
        std::ifstream m(root/"wild_mobs_superflat.txt"),d(root/"dropped_items_superflat.txt");
        ck(bool(m)&&bool(d),"durable owners");Wild_Mob_Save::Store store;store.load(m);
        std::map<std::string,float> expected={{"Web cow",10},{"Web pig",10},{"Web zombie",20},{"Web spider",8},{"Dry zombie",6}};
        store.each([&](const auto& r){
            if(auto it=expected.find(r.custom_name);it!=expected.end()){
                std::cout<<r.custom_name<<" hp="<<r.hp<<" feet="<<r.position.y<<'\n';
                ck(r.hp==it->second&&r.position.y>=7.f&&r.position.y<7.1f,"exact health and completed fall");
                expected.erase(it);
            }
        });ck(expected.empty(),"all five mobs persisted");
        std::cout<<"PASS durable web and dry controls.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Hostile landing";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=17.5f;
    World_File file(root/"world.json");ck(file.save(s),"world settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    const int xs[]={4,9,14,19,24};
    const char* names[]={"Web cow","Web pig","Web zombie","Web spider","Dry zombie"};
    for(int i=0;i<5;++i){
        const int x=xs[i];
        for(auto d:std::array<glm::ivec2,4>{{{1,0},{-1,0},{0,1},{0,-1}}})for(int y=7;y<=25;++y)c.set(x+d.x,y,8+d.y,B::Stone);
        c.set(x,26,8,B::Stone);
        if(i!=4)for(int y=7;y<=9;++y)c.set(x,y,8,Web_Contact::block);
    }
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"section");
    std::ofstream mobs(root/"wild_mobs_superflat.txt");mobs<<Wild_Mob_Save::magic<<'\n';
    for(int i=0;i<5;++i){
        Wild_Mob_Save::Record r;r.group=i==0?Wild_Mob_Save::Group::Passive:i==1?Wild_Mob_Save::Group::Pig:Wild_Mob_Save::Group::Hostile;
        r.kind=i==0?unsigned(Passive_Kind::Cow):unsigned(i==3?Hostile_Kind::Spider:Hostile_Kind::Zombie);r.tier=2;r.hp=i<2?10:i==3?16:20;
        r.position={xs[i]+.5f,i==3?14.f:17.f,8.5f};r.yaw=180;r.custom_name=names[i];
        Wild_Mob_Save::write(mobs,r);
    }
    ck(bool(mobs),"mob save");std::cout<<"PASS fresh web wells.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
