#include "core/game/Difficulty_Rules.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace D=Difficulty_Rules;using B=Block_Types;
static void ck(bool v,const char*m){if(!v)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1];const auto path=std::filesystem::path(argv[2]);World_File f(path/"world.json");World_Settings s;
    if(mode=="native"){
        ck(std::filesystem::create_directory(path),"new directory");ck(f.save(s),"legacy save");
        World_Settings t;ck(f.load(t)&&!t.difficulty,"missing field retains default marker");
        for(int difficulty:{D::peaceful,D::easy,D::normal,D::hard}){
            s.difficulty=difficulty;ck(f.save(s),"valid difficulty save");
            ck(f.load(t)&&t.difficulty==difficulty,"exact wire roundtrip");
            auto id=D::world_id(difficulty);ck(id&&D::from_world_id(*id)==difficulty,"wire ID");
        }
        s.difficulty=3;ck(!f.save(s)&&f.load(t)&&t.difficulty==D::hard,"invalid value leaves previous file");
        ck(!D::world_id(-2)&&!D::from_world_id(4),"invalid IDs rejected");
        std::cout<<"PASS legacy marker, four persistent difficulty values, invalid write rollback.\n";return 0;
    }
    if(mode.starts_with("verify-")){
        const auto value=D::parse(mode.substr(7));ck(value&&f.load(s)&&s.difficulty==value,"saved isolated difficulty");
        std::cout<<"PASS durable "<<D::name(*value)<<"\n";return 0;
    }
    ck((mode=="seed-legacy"||mode=="seed-hard")&&std::filesystem::create_directory(path),"fresh fixture");
    s.name=mode;s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.game_mode="creative";s.has_player_position=true;s.player_x=12.5f;s.player_y=705.f;s.player_z=12.5f;s.day_time=.25f;
    if(mode=="seed-hard")s.difficulty=D::hard;
    s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);
    ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    ck(f.save_chunk(0,22,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"platform");
    std::cout<<"PASS "<<mode<<" seed\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
