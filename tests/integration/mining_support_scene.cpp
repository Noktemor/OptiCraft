#include "world/blocks/Mining_Work.h"
#include "entities/player/Inventory.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <cmath>
using B=Block_Types;namespace fs=std::filesystem;
static constexpr B pick=static_cast<B>(92),ladder=static_cast<B>(411);
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void native(){
    for(bool wet:{false,true})for(bool pressure:{false,true})for(bool air:{false,true}){
        float expected=(wet?.5f:1.f)*(pressure?.5f:1.f)*(air?.2f:1.f);
        ck(std::abs(Mining_Work::seconds(1,wet,pressure,air)-expected)<1.e-6f,"all 8 factors");
    }
    float work=0;for(int i=0;i<5;++i)work+=Mining_Work::seconds(.05f,false,false,false);
    for(int i=0;i<25;++i)work+=Mining_Work::seconds(.05f,false,false,true);
    ck(std::abs(work-.5f)<1.e-5f,"transition preserves prior work");
    ck(std::abs(Mining_Work::seconds(0,true,true,true))<1.e-6f,"no time no progress");
    std::cout<<"PASS eight factor combinations, transition and zero dt\n";
}
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");if(argc==1){native();return 0;}
    ck(argc==4,"arguments");std::string mode=argv[1];bool air=std::string(argv[2])=="air";auto root=fs::path(argv[3]);World_File file(root/"world.json");
    World_Generator gen("Classic",31337,Dimension_Id::Superflat);gen.set_generation_algorithm(9);gen.set_hydrology_revision(2);const auto key=gen.get_storage_key();
    if(mode=="seed"){
        ck(fs::create_directories(root),"fresh");World_Settings s;s.name="Mining support";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=9.5f;s.player_y=7.f;s.player_z=14.5f;s.day_time=.25f;
        s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(s),"world");
        Chunk_Block_Grid grid;
        for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
        for(int y=7;y<=20;++y){grid.set(9,y,13,B::Stone);grid.set(9,y,15,B::Stone);grid.set(9,y,14,ladder);grid.set_meta(9,y,14,2);}
        ck(file.save_chunk(0,0,0,key,grid)&&file.flush_chunks(key),"floor, ladder and target wall");
        Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={pick,1};
        std::ofstream out(root/"inventory.txt");out<<inv.serialize();ck(bool(out),"inventory");return 0;
    }
    ck(mode=="verify","mode");World_Settings s;ck(file.load(s)&&s.has_player_position,"position");
    std::cout<<"player y "<<s.player_y<<'\n';ck(air?s.player_y>7.5f:std::abs(s.player_y-7.f)<.025f,"actual supported versus climbing player");
    Chunk_Block_Grid grid;ck(file.load_chunk(0,0,0,key,grid),"section");unsigned removed=0;
    for(int y=7;y<=20;++y){auto b=grid.get(9,y,13);ck(b==B::Stone||b==B::Air,"only target wall");removed+=b==B::Air;ck(grid.get(9,y,14)==ladder&&grid.get(9,y,15)==B::Stone,"ladder retained");}
    ck(removed==1,"one wall block mined");std::ifstream in(root/"inventory.txt");Inventory inv;inv.set_mode(Game_Mode::Survival);inv.deserialize(std::string(std::istreambuf_iterator<char>(in),{}));
    auto* tool=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);ck(tool&&tool->type==pick&&tool->damage==1,"exact one wear");
    std::cout<<"PASS actual mining "<<(air?"air":"ground")<<" one block and wear\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
