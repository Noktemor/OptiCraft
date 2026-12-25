#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/transport/Row_Boats.h"
#include "mobs/Wild_Mob_Save.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];
    World_File file(root/"world.json");
    if(mode=="verify"){
        Row_Boats boats;ck(boats.open(root/"row_boats_superflat.txt")&&boats.boats().size()==3,"three persistent boats");
        const auto& b=boats.boats();
        const float want[]={7.18f,7.875f,7.18f};
        for(size_t i=0;i<b.size();++i){std::cout<<"Boat "<<i<<" feet "<<b[i].position.y<<" velocity "<<b[i].fall_speed<<'\n';ck(std::abs(b[i].position.y-want[i])<.025f&&b[i].fall_speed==0.f,"landed and stopped");}
        ck(b[2].animal==1&&b[0].animal==0&&b[1].animal==0,"typed token retained");
        std::ifstream in(root/"boat_animals_superflat.txt");std::string header;uint64_t id=0;ck(bool(std::getline(in,header))&&header=="OC_BOAT_ANIMALS_1"&&bool(in>>id)&&id==1,"passenger owner");
        std::string tail;std::getline(in,tail);std::istringstream row(tail);Wild_Mob_Save::Record r;ck(Wild_Mob_Save::read(row,r,14)&&r.group==Wild_Mob_Save::Group::Pig&&r.hp==7.f&&r.custom_name=="Falling pig","pig exact owner");
        ck(glm::distance(r.position,Row_Boats::animal_seat(b[2]))<.03f,"pig moved to real seat");
        in>>std::ws;ck(in.eof(),"one passenger");
        std::cout<<"PASS actual fall to land, water and named passenger.\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh");
    World_Settings w;w.name="Falling boats";w.seed=31337;w.generation_algorithm=9;w.hydrology_revision=2;w.dimension="superflat";w.game_mode="creative";w.difficulty=0;
    w.has_player_position=true;w.player_x=15.5f;w.player_y=8.f;w.player_z=15.5f;w.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(w),"world");
    World_Generator g("Classic",w.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);Chunk_Block_Grid grid;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    for(int x=9;x<=13;++x)for(int z=3;z<=7;++z)grid.set(x,7,z,(x==9||x==13||z==3||z==7)?B::Stone:B::Water);
    grid.set(5,8,5,B::Stone);grid.set(11,15,5,B::Stone);grid.set(17,8,5,B::Stone);
    ck(file.save_chunk(0,0,0,g.get_storage_key(),grid)&&file.flush_chunks(g.get_storage_key()),"grid");
    std::ofstream boat(root/"row_boats_superflat.txt");boat<<"OPTICRAFT_ROW_BOATS 3\n3 2\n5.5 9.18 5.5 0 0 0\n11.5 16.18 5.5 0 0 0\n17.5 9.18 5.5 0 0 1\n";ck(bool(boat),"boats");
    Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Pig;r.kind=0;r.hp=7.f;r.custom_name="Falling pig";r.position={17.5f,9.30f,5.62f};
    std::ofstream pig(root/"boat_animals_superflat.txt");pig<<"OC_BOAT_ANIMALS_1\n1 ";Wild_Mob_Save::write(pig,r,14);ck(bool(pig),"seated pig");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
