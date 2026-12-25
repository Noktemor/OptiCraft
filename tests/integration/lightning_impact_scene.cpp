#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);constexpr int cy=22,y=705;
    World_Generator g("Classic",31337,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    const auto key=g.get_storage_key();World_File file(root/"world.json");
    const auto mobs=root/"wild_mobs.txt";
    if(argc==3){
        ck(std::string(argv[2])=="--verify","verify");Chunk_Block_Grid b;ck(file.load_chunk(0,cy,0,key,b),"platform");
        ck(b.get(16,1,16)==B::Lightning_Rod,"rod intact");
        std::ifstream in(mobs);ck(bool(in),"wild record");Wild_Mob_Save::Store store;store.load(in);bool open=false,safe=false;
        store.each([&](const auto&r){
            if(r.group!=Wild_Mob_Save::Group::Pig)return;
            if(r.custom_name=="Open pig"){ck(r.hp==5.f,"exposed pig got one strike");open=true;}
            if(r.custom_name=="Sheltered pig"){ck(r.hp==10.f,"roof protects pig");safe=true;}
        });
        ck(open&&safe,"both animals durable");
        std::cout<<"PASS exposed pig 10->5, roofed pig 10->10, rod intact in saved Overworld.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Lightning physical strike";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=y;s.player_z=18.5f;
    ck(file.save(s),"world");
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        if(cx==0&&cz==0){
            for(auto p:std::array<glm::ivec2,8>{{{15,14},{17,14},{16,13},{16,15},{17,16},{19,16},{18,15},{18,17}}})
                b.set(p.x,1,p.y,B::Stone);
            b.set(18,3,16,B::Stone);
        }
        ck(file.save_chunk(cx,cy,cz,key,b),"platform section");
    }
    ck(file.flush_chunks(key),"platform flush");
    std::ofstream out(mobs);out<<Wild_Mob_Save::magic<<'\n';
    for(unsigned i=0;i<2;++i){Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Pig;r.kind=0;r.hp=10;
        r.position=i?glm::vec3(18.5f,y,16.5f):glm::vec3(16.5f,y,14.5f);r.custom_name=i?"Sheltered pig":"Open pig";Wild_Mob_Save::write(out,r);}
    ck(bool(out),"pig seed");
    std::cout<<"PASS high exposed natural-strike test platform and two real pigs.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
