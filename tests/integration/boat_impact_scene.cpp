#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/transport/Row_Boats.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];const bool drop=std::string(argv[3])=="drops";
    World_File file(root/"world.json");
    if(mode=="verify"){
        Row_Boats boats;ck(boats.open(root/"row_boats_superflat.txt")&&boats.boats().size()==2,"only two intact hulls");
        const auto& b=boats.boats();
        ck(b[0].position.x==11.5f&&std::abs(b[0].position.y-7.875f)<.025f&&!b[0].pending_impact,"long fall in water survives");
        ck(b[1].position.x==24.5f&&std::abs(b[1].position.y-7.18f)<.025f&&!b[1].pending_impact,"short dry fall survives");
        std::ifstream in(root/"boat_animals_superflat.txt");std::string header;ck(bool(std::getline(in,header))&&header=="OC_BOAT_ANIMALS_1","passenger owner file");in>>std::ws;ck(in.eof(),"no phantom passenger");
        std::ifstream wild(root/"wild_mobs_superflat.txt");ck(bool(wild),"wild animal file");Wild_Mob_Save::Store st;st.load(wild);unsigned pigs=0;
        st.each([&](const Wild_Mob_Save::Record& r){if(r.custom_name=="Impact pig"){++pigs;ck(r.group==Wild_Mob_Save::Group::Pig&&r.hp==7.f,"same healthy pig");}});ck(pigs==1,"one ordinary passenger returned");
        Dropped_Item_Manager d;std::ifstream di(root/"dropped_items_superflat.txt");if(di)ck(d.load(di),"drops codec");unsigned planks=0,sticks=0,hulls=0;
        for(const auto& a:d.get_items()){if(a.stack.type==Row_Boats::crash_planks)planks+=a.stack.count;if(a.stack.type==B::Stick)sticks+=a.stack.count;if(a.stack.type==B::Row_Boat)hulls+=a.stack.count;}
        ck(planks==(drop?6u:0u)&&sticks==(drop?4u:0u)&&!hulls,"exact wreckage and no hull duplication");
        std::cout<<"PASS dry impact, water, short fall, pig released, planks "<<planks<<" sticks "<<sticks<<"\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh");
    World_Settings w;w.name="Boat hard landing";w.seed=31337;w.generation_algorithm=9;w.hydrology_revision=2;w.dimension="superflat";w.game_mode="creative";w.difficulty=0;
    w.has_player_position=true;w.player_x=15.5f;w.player_y=8.f;w.player_z=15.5f;w.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);w.game_rules.set(World_Game_Rules::Rule::Entity_Drops,drop);ck(file.save(w),"world");
    World_Generator g("Classic",w.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);Chunk_Block_Grid grid;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    for(int x=9;x<=13;++x)for(int z=3;z<=7;++z)grid.set(x,7,z,(x==9||x==13||z==3||z==7)?B::Stone:B::Water);
    for(int x:{5,11,17})grid.set(x,15,5,B::Stone);grid.set(24,8,5,B::Stone);
    ck(file.save_chunk(0,0,0,g.get_storage_key(),grid)&&file.flush_chunks(g.get_storage_key()),"grid");
    std::ofstream boat(root/"row_boats_superflat.txt");boat<<"OPTICRAFT_ROW_BOATS 3\n4 2\n5.5 16.18 5.5 0 0 0\n11.5 16.18 5.5 0 0 0\n17.5 16.18 5.5 0 0 1\n24.5 9.18 5.5 0 0 0\n";ck(bool(boat),"boats");
    Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Pig;r.kind=0;r.hp=7.f;r.custom_name="Impact pig";r.position={17.5f,16.30f,5.62f};
    std::ofstream pig(root/"boat_animals_superflat.txt");pig<<"OC_BOAT_ANIMALS_1\n1 ";Wild_Mob_Save::write(pig,r,14);ck(bool(pig),"seated pig");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
