#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/transport/Rail_Carts.h"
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
    const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];World_File file(root/"world.json");
    if(mode=="verify"){
        Rail_Carts carts;ck(carts.open(root/"rail_carts_superflat.txt")&&carts.carts().size()==3,"three carts");
        const auto& c=carts.carts();
        for(size_t i=0;i<c.size();++i){std::cout<<"Cart "<<i<<" feet "<<c[i].position().y<<" off "<<c[i].derailed<<'\n';ck(std::abs(c[i].position().y-7.08f)<.025f&&c[i].fall_speed==0.f,"landed");}
        ck(c[0].derailed&&c[0].cargo&&c[0].cargo->slots[0].type==B::Gold_Ingot&&c[0].cargo->slots[0].count==3,"cargo exact");
        ck(c[1].derailed&&c[1].animal==1&&!c[2].derailed,"passenger and replaced rail");
        std::ifstream in(root/"boat_animals_superflat.txt");std::string header;uint64_t id=0;ck(bool(std::getline(in,header))&&header=="OC_BOAT_ANIMALS_1"&&bool(in>>id)&&id==1,"animal file");
        std::string tail;std::getline(in,tail);std::istringstream row(tail);Wild_Mob_Save::Record r;ck(Wild_Mob_Save::read(row,r,14)&&r.hp==7.f&&r.custom_name=="Rail pig","pig exact");
        ck(glm::distance(r.position,Rail_Carts::animal_seat(c[1]))<.03f,"pig moved with hull");
        std::cout<<"PASS actual rail loss, two drops, cargo/passenger and replaced rail.\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh");
    World_Settings w;w.name="Falling carts";w.seed=31337;w.generation_algorithm=9;w.hydrology_revision=2;w.dimension="superflat";w.game_mode="creative";w.difficulty=0;
    w.has_player_position=true;w.player_x=15.5f;w.player_y=8.f;w.player_z=15.5f;w.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(w),"world");
    World_Generator g("Classic",w.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);Chunk_Block_Grid grid;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    for(int x:{5,11}){grid.set(x,14,5,B::Stone);grid.set(x,15,5,B::Mine_Rail);}
    grid.set(17,7,5,B::Mine_Rail);
    ck(file.save_chunk(0,0,0,g.get_storage_key(),grid)&&file.flush_chunks(g.get_storage_key()),"grid");
    Rail_Carts carts;ck(carts.spawn({5,15,5},0,true)&&carts.spawn({11,15,5},0)&&carts.spawn({17,7,5},0),"three carts");
    carts.carts()[0].cargo->slots[0]={B::Gold_Ingot,3};ck(carts.board_animal(1,1),"pig token");
    std::ofstream c(root/"rail_carts_superflat.txt");carts.write(c);ck(bool(c),"carts");
    std::ofstream boats(root/"row_boats_superflat.txt");boats<<"OPTICRAFT_ROW_BOATS 3\n0 2\n";ck(bool(boats),"allocator");
    Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Pig;r.kind=0;r.hp=7.f;r.custom_name="Rail pig";r.position={11.5f,15.18f,5.5f};
    std::ofstream pig(root/"boat_animals_superflat.txt");pig<<"OC_BOAT_ANIMALS_1\n1 ";Wild_Mob_Save::write(pig,r,14);ck(bool(pig),"seated pig");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
