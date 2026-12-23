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
    const World_File legacy("legacy.json");
    {std::ofstream out(legacy.get_path());out<<old_row;}
    for(const std::string fields:{
        "",
        "\"other\": {\"bird_raids_v1\":1},",
        "\"bird_raids_v1\":1,\"bird_raids_v1\":1,",
        "\"bird_raids_v1\":\"1\",",
        "\"bird_raids_v1\":1.0,",
        "\"bird_raids_v1\":0,\"bird_raid_last_day\":0,"
    }){
        auto src=std::string(old_row);src.insert(src.find("\n")+1,fields);
        {std::ofstream file("state.json");file<<src;}
        const World_File file("state.json");World_Settings st;st.bird_raids_v1=true;st.bird_raid_last_day=8;
        assert(file.load(st)&&!st.bird_raids_v1&&st.bird_raid_last_day==-1);
        assert(file.save(st)&&bytes("state.json")==old_row);
    }
    for(const std::string suffix:{
        "\"bird_raid_last_day\": 0.5,",
        "\"bird_raid_last_day\": 01,",
        "\"bird_raid_last_day\": 0garbage,",
        "\"bird_raid_last_day\": -1,",
        "\"bird_raid_last_day\": 2147483648,",
        "\"bird_raid_last_day\": 4294967296,",
        "\"extra\": {\"bird_raid_last_day\":0},",
        "\"bird_raid_last_day\":0,\"bird_raid_last_day\":1,"
    }){
        auto src=std::string(old_row);src.insert(src.find("\n")+1,"\"bird_raids_v1\":1,"+suffix);
        {std::ofstream o("state.json");o<<src;}
        const World_File file("state.json");World_Settings bad;
        assert(file.load(bad)&&bad.bird_raids_v1&&bad.bird_raid_last_day==-1);
    }
    {
        const World_File old_web("state.json");
        auto src=std::string(old_row);src.insert(src.find("  \"player_x\""),"  \"web_riders_v1\": 1,\n  \"web_rider_last_day\": 21,\n");
        // First verify the Web-only canonical file round trips exactly, then
        // enable only Bird and verify that disabling Web doesn't clear its day.
        {std::ofstream out("state.json");out<<src;}
        World_Settings before;
        assert(old_web.load(before)&&before.web_riders_v1&&before.web_rider_last_day==21);
        assert(!before.bird_raids_v1&&before.bird_raid_last_day==-1);
        assert(old_web.save(before)&&bytes("state.json")==src);
        before.bird_raids_v1=true;before.bird_raid_last_day=0;
        assert(old_web.save(before));World_Settings both;
        assert(old_web.load(both)&&both.web_riders_v1&&both.web_rider_last_day==21&&both.bird_raids_v1&&both.bird_raid_last_day==0);
        both.web_riders_v1=false;
        assert(old_web.save(both)&&old_web.load(both)&&!both.web_riders_v1&&both.web_rider_last_day==-1&&both.bird_raids_v1&&both.bird_raid_last_day==0);
    }
    const World_File file("state.json");
    {std::ofstream out("state.json");out<<old_row;}
    World_Settings st;assert(file.load(st));st.dimension="overworld";st.bird_raids_v1=true;st.bird_raid_last_day=0;
    assert(file.save(st));assert(bytes("state.json").find("\"bird_raid_last_day\": 0")!=std::string::npos);
    for(const auto* dim:{"overworld","nether","end","overworld"}){
        World_Settings fresh;assert(file.load(fresh)&&fresh.bird_raids_v1&&fresh.bird_raid_last_day==0);
        fresh.dimension=dim;assert(file.save(fresh));
        World_Settings reopened;assert(file.load(reopened)&&reopened.dimension==dim&&reopened.bird_raid_last_day==0);
    }
    std::cout<<"PASS exact World_File legacy and Web-only bytes; independent gates/days, nested/malformed/duplicated opt-in rejected, day zero persists across overworld/nether/end world JSON reopens\n";
}
