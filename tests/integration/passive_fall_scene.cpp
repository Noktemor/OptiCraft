#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/animals/Passive_Animal.h"
#include "world/crafting/Hay_Bale.h"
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
        std::ifstream m(root/"wild_mobs_superflat.txt");ck(bool(m),"durable animals");
        Wild_Mob_Save::Store store;store.load(m);
        std::map<std::string,float> expected={{"Fall cow dry",2},{"Fall sheep dry",2},{"Fall cow hay",8},{"Fall sheep water",8},{"Fall cow slime",10},{"Fall chicken",4}};
        store.each([&](const auto& r){
            if(auto it=expected.find(r.custom_name);it!=expected.end()){
                if(r.hp!=it->second)std::cerr<<r.custom_name<<" expected "<<it->second<<" got "<<r.hp<<" y="<<r.position.y<<'\n';
                ck(r.hp==it->second,"exact health");
                if(r.custom_name=="Fall chicken")ck(r.position.y>=7.f&&r.position.y<7.1f,"chicken actually landed");
                expected.erase(it);
            }
        });ck(expected.empty(),"all six animals persist");
        std::cout<<"PASS durable cow sheep chicken dry/soft/water/slime and slow safe landing.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Passive landing";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=17.5f;
    World_File file(root/"world.json");ck(file.save(s),"world settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    const int xs[]={4,8,12,16,20,24};
    const char* names[]={"Fall cow dry","Fall sheep dry","Fall cow hay","Fall sheep water","Fall cow slime","Fall chicken"};
    const Passive_Kind kinds[]={Passive_Kind::Cow,Passive_Kind::Sheep,Passive_Kind::Cow,Passive_Kind::Sheep,Passive_Kind::Cow,Passive_Kind::Chicken};
    const float heights[]={14.f,13.f,17.f,17.f,17.f,20.f};
    for(int x:xs){
        for(auto d:std::array<glm::ivec2,4>{{{1,0},{-1,0},{0,1},{0,-1}}})for(int y=7;y<=23;++y)c.set(x+d.x,y,8+d.y,B::Stone);
        c.set(x,24,8,B::Stone);
    }
    c.set(xs[2],6,8,Hay_Bale::block);c.set(xs[4],6,8,B::Slime_Block);
    for(int y=7;y<=10;++y)c.set(xs[3],y,8,B::Water);
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"section");
    std::ofstream mobs(root/"wild_mobs_superflat.txt");mobs<<Wild_Mob_Save::magic<<'\n';
    for(int i=0;i<6;++i){
        Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Passive;r.kind=unsigned(kinds[i]);r.hp=passive_stats(kinds[i]).max_health;
        r.position={xs[i]+.5f,heights[i],8.5f};r.yaw=180;r.custom_name=names[i];Wild_Mob_Save::write(mobs,r);
    }
    ck(bool(mobs),"mob save");std::cout<<"PASS fresh passive tall wells.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
