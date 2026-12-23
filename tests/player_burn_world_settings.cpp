#include "entities/effects/Player_Burn.h"
#include "world/storage/World_File.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
namespace fs=std::filesystem;
static std::string bytes(const fs::path& p){
    std::ifstream in(p,std::ios::binary);assert(in);
    return {std::istreambuf_iterator<char>(in),{}};
}
struct Scratch {
    fs::path start=fs::current_path();
    fs::path path=fs::temp_directory_path()/("opticraft-burn-settings-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Scratch(){const bool made=fs::create_directories(path);assert(made);fs::current_path(path);}
    ~Scratch(){std::error_code error;fs::current_path(start,error);fs::remove_all(path,error);}
};

int main(){
    Scratch tmp;
    const World_File file{"world.json"};
    World_Settings baseline;
    baseline.seed=140;baseline.generation_algorithm=9;baseline.name="pinned";
    baseline.player_effects="1 0 0 0 0";
    baseline.player_absorption=245;
    baseline.storm_raid_v1=true;
    assert(file.save(baseline));
    const auto legacy=bytes(file.get_path());
    auto run=[&](const std::string& extra,uint32_t value){
        std::string row=legacy;row.insert(row.find('\n')+1,extra);
        {std::ofstream out(file.get_path()); assert(out);out<<row;}
        World_Settings read;
        assert(file.load(read));
        assert(read.player_burn_v1==value&&read.player_absorption==245&&read.player_effects=="1 0 0 0 0");
        assert(read.storm_raid_v1&&read.seed==140&&read.generation_algorithm==9);
        assert(file.save(read));
        if(value==0)assert(bytes(file.get_path())==legacy);
    };
    run("",0);
    for(const auto* bad:{
        "\"other\":{\"player_burn_v1\":2570},","\"player_burn_v1\":null,",
        "\"player_burn_v1\":-1,","\"player_burn_v1\":\"2570\",",
        "\"player_burn_v1\":4294967296,","\"player_burn_v1\":9999999,",
        "\"player_burn_v1\":2570.5,","\"player_burn_v1\":2570,\"player_burn_v1\":2570,",
        "\"player_burn_v1\":02570,","\"player_burn_v1\":2560,",
        "\"player_burn_v1\":2591,","\"player_burn_v1\":0,"
    })run(bad,0);
    Player_Burn::State s;
    s.advance(4,0);
    for(int i=0;i<13;++i)s.advance(0,0);
    assert(s.remaining()==67&&s.until_pulse()==7);
    run("\"player_burn_v1\":"+std::to_string(s.pack())+",",s.pack());
    World_Settings still;
    assert(file.load(still)&&still.player_burn_v1==s.pack());
    s=Player_Burn::State::unpack(still.player_burn_v1);
    for(int i=0;i<6;++i)assert(!s.advance(0,0).pulse);
    assert(s.advance(0,0).pulse);
    std::cout<<"PASS optional versioned World_File burn state, no old bytes changed, bounded/tamper rejection and exact post-reopen phase\n";
}
