#include "core/game/World_Game_Rules.h"
#include "core/game/Weather_State.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool v,const char*m){if(!v)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1];const auto path=std::filesystem::path(argv[2]);World_Settings s;World_File f(path/"world.json");
    if(mode.starts_with("verify")){
        ck(f.load(s)&&s.weather_state&&!s.game_rules.enabled(World_Game_Rules::Rule::Weather),"saved frozen weather");
        const auto w=*s.weather_state;
        if(mode=="verify-thunder")ck(w.kind==2&&w.remaining==1200&&w.directed&&w.serial>0,"frozen storm with live strikes");
        else ck(w.kind==0&&w.remaining==0&&!w.directed,"manual clear persisted");
        std::cout<<"PASS "<<mode<<" kind="<<w.kind<<" storm="<<w.remaining<<" serial="<<w.serial<<"\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directory(path),"fresh fixture");s.name="Weather rules";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.game_mode="creative";
    s.has_player_position=true;s.player_x=12.5f;s.player_y=705.f;s.player_z=12.5f;s.day_time=.25f;
    ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    ck(f.save_chunk(0,22,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"platform");
    std::cout<<"PASS weather rule scene\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
