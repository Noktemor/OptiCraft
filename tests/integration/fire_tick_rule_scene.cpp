#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "world/decoration/Precipitation_Climate.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==3||argc==4)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);const auto climate=std::string(argv[2]);const bool wet=true,snow=false;
    auto biome=wet?Biome_Id::Plains:snow?Biome_Id::Snowy_Taiga:Biome_Id::Desert;
    World_Generator gen("Classic",31337,Dimension_Id::Superflat);gen.set_generation_algorithm(9);gen.set_hydrology_revision(2);gen.set_biome(biome);
    const auto key=gen.get_storage_key();World_File file(root/"world.json");
    if(argc==4){
        const bool frozen=std::string(argv[3])=="--frozen";World_Settings saved;ck(file.load(saved)&&saved.game_rules.enabled(World_Game_Rules::Rule::Fire_Tick)!=frozen,"saved fire rule");Chunk_Block_Grid b;ck(file.load_chunk(0,0,0,key,b),"load saved");
        ck(b.get(8,7,8)==(frozen?B::Fire:B::Air)&&b.get(12,7,8)==B::Fire&&b.get(16,7,8)==B::Fire,"exact exposed and two covered fires");
        std::ifstream in(root/"fires_superflat.txt");ck(bool(in),"fire journal");int x,y,z,n;bool exposed=false,solid=false,glass=false;
        while(in>>x>>y>>z>>n){if(x==8&&y==7&&z==8)exposed=true;if(x==12&&y==7&&z==8)solid=true;if(x==16&&y==7&&z==8)glass=true;if(frozen)ck(n==60,"unchanged stored fire lifetime");}
        ck(exposed==frozen&&solid&&glass,"tracked state exact");
        std::cout<<"PASS durable fire tick "<<(frozen?"frozen":"enabled")<<" exposure and covered fires.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh");
    World_Settings s;s.name="Rain on fire";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.biome=biome_name(biome);s.game_mode="creative";s.has_player_position=true;s.player_x=12.5f;s.player_y=7.f;s.player_z=13.5f;
    s.game_rules.set(World_Game_Rules::Rule::Fire_Tick,false);ck(file.save(s),"settings");Chunk_Block_Grid b;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
    for(int x:{8,12,16})b.set(x,7,8,B::Fire);
    b.set(12,10,8,B::Stone);b.set(16,10,8,static_cast<B>(260));
    ck(file.save_chunk(0,0,0,key,b)&&file.flush_chunks(key),"save section");
    std::ofstream out(root/"fires_superflat.txt");for(int x:{8,12,16})out<<x<<" 7 8 60\n";ck(bool(out),"fire records");
    std::cout<<"PASS "<<climate<<" seeded exposed, solid and glass roof fires.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
