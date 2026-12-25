#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Owned_Animal_Save.h"
#include "entities/animals/Passive_Animal.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <cmath>
using B=Block_Types;using K=Aquatic::Kind;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==5&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1],owner=argv[3],soil=argv[4];const auto root=fs::path(argv[2]);const bool land=owner=="land";ck(land||owner=="surface","owner");
    ck(soil=="path"||soil=="farmland","soil");const B type=soil=="path"?B::Tamped_Path:B::Farmland;
    World_File file(root/"world.json");const float base=land?704.f:6.f,expected=base+.9385f;
    if(mode=="seed"){
        ck(fs::create_directories(root),"fresh");World_Settings s;s.name="Low soil contact";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension=land?"overworld":"superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=24.5f;s.player_y=base+(soil=="farmland"?1.15f:3.f);s.player_z=8.5f;s.day_time=.25f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);if(soil=="farmland")s.game_rules.random_tick_speed=0;ck(file.save(s),"world");
        World_Generator g("Classic",s.seed,land?Dimension_Id::Overworld:Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
        Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=(land?0:6);++y)grid.set(x,y,z,y==(land?0:6)&&x>=16?type:B::Stone);
        ck(file.save_chunk(0,land?22:0,0,key,grid)&&file.flush_chunks(key),"floor");
        if(!land){
            std::ofstream out(root/"wild_mobs_superflat.txt");out<<Wild_Mob_Save::magic<<'\n';
            for(int i=0;i<2;++i){Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Passive;r.kind=unsigned(Passive_Kind::Cow);r.position={i?24.5f:8.5f,7,13.5f};r.hp=10;r.custom_name=i?"Low cow":"Stone cow";Wild_Mob_Save::write(out,r);}ck(bool(out),"cows");
        }else{
            std::ofstream pets(root/"pets.txt");pets<<Pet_Save::magic<<'\n';
            for(int i=0;i<2;++i){Pet_Save::Record r;r.kind=i?K::Cat:K::Dog;r.position={i?24.5f:5.5f,705,9.5f};r.health=Aquatic::get(r.kind).hp;r.custom_name=i?"Low cat":"Stone dog";r.state.tamed=true;r.state.sitting=true;Pet_Save::write(pets,r);}ck(bool(pets),"pets");
            std::ofstream residents(root/"villagers.txt");residents<<"VILLAGE_1 100\nR 41 25.5 705 13.5 0 0 0 0 0 0 0 0 0 600 20 0 \"\"\nG 42 25.5 705 18.5 25.5 705 18.5 100 \"\" 1\n";ck(bool(residents),"village");
        }
        return 0;
    }
    ck(mode=="verify","mode");World_Settings s;ck(file.load(s)&&s.has_player_position,"player save");World_Generator g("Classic",s.seed,land?Dimension_Id::Overworld:Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);Chunk_Block_Grid grid;ck(file.load_chunk(0,land?22:0,0,g.get_storage_key(),grid),"saved floor");
    std::cout<<"player floor "<<int(grid.get(24,land?0:6,8))<<" feet "<<s.player_y<<'\n';ck(grid.get(24,land?0:6,8)==type,"soil remains shaped");ck(std::abs(s.player_y-expected)<.025f,"player exact support");
    unsigned n=0;
    if(!land){std::ifstream in(root/"wild_mobs_superflat.txt");Wild_Mob_Save::Store store;store.load(in);store.each([&](const auto&r){if(r.custom_name=="Low cow"||r.custom_name=="Stone cow"){++n;std::cout<<r.custom_name<<" feet "<<r.position.y<<'\n';ck(std::abs(r.position.y-(r.custom_name=="Low cow"?expected:7.001f))<.035f,"cow exact support");}});ck(n==2,"both cows");}
    else{
        std::ifstream pets(root/"pets.txt");ck(Owned_Animal_Save::read_all(pets,[&](const Pet_Save::Record&r){if(r.custom_name=="Low cat"||r.custom_name=="Stone dog"){++n;std::cout<<r.custom_name<<" feet "<<r.position.y<<'\n';ck(std::abs(r.position.y-(r.custom_name=="Low cat"?expected:705.f))<.025f&&r.state.sitting,"pet support");}},[](auto const&){}),"pets");ck(n==2,"pets retained");
        n=0;std::ifstream in(root/"villagers.txt");std::string line;while(std::getline(in,line)){std::istringstream row(line);std::string tag;unsigned id;float x,y,z;if(row>>tag>>id>>x>>y>>z&&(id==41||id==42)&&(tag=="R"||tag=="G")){++n;std::cout<<tag<<" feet "<<y<<'\n';ck(std::abs(y-expected)<.025f,"village support");}}ck(n==2,"village owners");
    }
    std::cout<<"PASS actual "<<soil<<" "<<owner<<" 15/16 contact saved\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
