#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "world/decoration/Precipitation_Climate.h"
#include "mobs/Pet_Save.h"
#include "mobs/Owned_Animal_Save.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];
    if(argc==3){
        std::ifstream in(root/"pets.txt");ck(bool(in),"saved pets");unsigned seen=0;
        ck(Owned_Animal_Save::read_all(in,[&](const auto&r){if(r.custom_name=="Wet dog"||r.custom_name=="Roof wolf"){ck(r.state.sitting&&r.health==5.f,"exact health and owner stance");++seen;}},[](const auto&){}),"owner records");
        ck(seen==2,"two named pets");return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"root");
    World_Settings s;s.name="Canine wet and dry";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=12.5f;s.player_y=705.f;s.player_z=12.5f;s.day_time=.5f;
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    glm::ivec2 open{-1,-1},shelter{-1,-1};
    for(int z=5;z<23;++z)for(int x=5;x<23;++x){
        if(Precipitation_Climate::classify(g.biome_id(x,705,z))!=Precipitation_Climate::Kind::Rain)continue;
        if(open.x<0){open={x,z};continue;}
        if(shelter.x<0&&glm::distance(glm::vec2(open),glm::vec2(x,z))>=4.f){shelter={x,z};break;}
    }
    ck(open.x>=0&&shelter.x>=0,"rain biome fixture positions");s.player_x=float(open.x)+2.5f;s.player_z=float(open.y)+3.5f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    c.set(shelter.x,4,shelter.y,static_cast<B>(260));
    ck(f.save_chunk(0,22,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"platform roof");
    std::ofstream out(root/"pets.txt");out<<Pet_Save::magic<<'\n';
    for(bool covered:{false,true}){Pet_Save::Record r;r.kind=covered?Aquatic::Kind::Wolf:Aquatic::Kind::Dog;r.health=5.f;r.state.tamed=true;r.state.sitting=true;r.custom_name=covered?"Roof wolf":"Wet dog";const auto p=covered?shelter:open;r.position={float(p.x)+.5f,705.f,float(p.y)+.5f};Pet_Save::write(out,r);}
    ck(bool(out),"pets");
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
