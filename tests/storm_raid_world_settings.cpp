#include "core/game/World_Catalog.h"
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
    fs::path path=fs::temp_directory_path()/("opticraft-bird-settings-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Scratch(){const bool made=fs::create_directories(path);assert(made);fs::current_path(path);}
    ~Scratch(){std::error_code error;fs::current_path(start,error);fs::remove_all(path,error);}
};

int main(){
    Scratch scratch;
    static constexpr std::string_view old_row=R"JSON({
  "name": "Existing Dry World",
  "generation_folder": "Classic",
  "seed": 96,
  "generation_algorithm": 9,
  "dimension": "end",
  "biome": "Plains",
  "game_mode": "survival",
  "last_played": "2000-01-01 12:00",
  "classic_landmarks": 1,
  "stone_borer_nests": 1,
  "heathwatch_landmarks": 1,
  "rift_equipment_rewards": 1,
  "rift_shrines": 1,
  "snow_refuges": 1,
  "player_x": -10.5,
  "player_y": 72.5,
  "player_z": 51.5,
  "enchant_seed": 9,
  "player_absorption": 2,
  "player_effects": "",
  "celestial_progress": 0,
  "day_time": 0.25,
  "day_count": 3
}
)JSON";
    using namespace Storm_Raid_State;
    const World_File file("state.json");
    auto checked=[&](std::string extra,State expected,bool enabled=true){
        auto src=std::string(old_row);src.insert(src.find('\n')+1,extra);
        {std::ofstream out(file.get_path());out<<src;}
        World_Settings st;
        assert(file.load(st)&&st.storm_raid_v1==enabled&&st.storm_raid==expected);
        return st;
    };
    auto legacy=checked("",{},false);
    assert(file.save(legacy)&&bytes(file.get_path())==old_row);
    auto inactive=checked("\"storm_raid_state\":\"S1 S\",",{},false);
    assert(file.save(inactive)&&bytes(file.get_path())==old_row);
    for(const std::string_view suffix:{
        "", "\"ignored\":{\"storm_raid_state\":\"S1 S\"},",
        "\"name_has_raid_key\":\"storm_raid_state\","
    }){
        auto clean=checked("\"storm_raid_v1\":1,"+std::string(suffix),{});
        assert(file.save(clean)&&bytes(file.get_path()).find("\"storm_raid_state\"")==std::string::npos);
    }
    for(const std::string_view suffix:{
        "\"storm_raid_state\":null,", "\"storm_raid_state\":0,", "\"storm_raid_state\":true,",
        "\"storm_raid_state\":{},", "\"storm_raid_state\":[],",
        "\"storm_raid_state\":\"\",", "\"storm_raid_state\":\"S2 S\",",
        "\"storm_raid_state\":\"S1 W 0 40 0 0 1\",",
        "\"storm_raid_state\":\"S1 W 0 40 0 10\",",
        "\"storm_raid_state\":\"S1 \\u0053\",",
        "\"storm_raid_state\":\"S1 P 0 40 0 0 1\",\"storm_raid_state\":\"S1 W 0 40 0 10 1\","
    }){
        const auto bad=checked("\"storm_raid_v1\":1,"+std::string(suffix),spent);
        assert(file.save(bad)&&bytes(file.get_path()).find("\"storm_raid_state\": \"S1 S\"")!=std::string::npos);
    }
    auto st=checked("\"storm_raid_v1\":1,\"web_riders_v1\":1,\"web_rider_last_day\":21,\"bird_raids_v1\":1,\"bird_raid_last_day\":0,",{});
    assert(offer(st.storm_raid,-330,42,701,UINT64_MAX));
    auto step=[&](const char* dimension){
        st.dimension=dimension;
        const auto want=st.storm_raid;
        assert(file.save(st));
        World_Settings reopened;
        assert(file.load(reopened)&&reopened.dimension==dimension&&reopened.storm_raid_v1&&reopened.storm_raid==want);
        assert(reopened.web_riders_v1&&reopened.web_rider_last_day==21&&reopened.bird_raids_v1&&reopened.bird_raid_last_day==0);
        st=reopened;
    };
    step("overworld");assert(begin(st.storm_raid,24));step("nether");
    assert(advance(st.storm_raid)&&st.storm_raid.ticks==23);step("end");
    while(advance(st.storm_raid)){}
    step("overworld");assert(consume(st.storm_raid));step("overworld");
    assert(!offer(st.storm_raid,1,2,3,4)&&!consume(st.storm_raid));
    std::cout<<"PASS exact Storm Raid World_File: old bytes, nested ignored, malformed/duplicate fail closed, Before/Mid/Ready/Spent across settings reopens and independent old pair days\n";
}
