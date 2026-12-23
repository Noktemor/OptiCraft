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
    fs::path path=fs::temp_directory_path()/("opticraft-bastion-foundry-settings-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Scratch(){const bool made=fs::create_directories(path);assert(made);fs::current_path(path);}
    ~Scratch(){std::error_code error;fs::current_path(start,error);fs::remove_all(path,error);}
};

int main(){
    Scratch scratch;
    static constexpr std::string_view old_row=R"JSON({
  "name": "Existing Nether World",
  "generation_folder": "Classic",
  "seed": 96,
  "generation_algorithm": 9,
  "dimension": "nether",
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
    const World_File file("state.json");
    for(const std::string entry:{
        "", "\"foreign\":{\"bastion_foundry\":1},",
        "\"bastion_foundry\":1,\"bastion_foundry\":1,",
        "\"bastion_foundry\":1.0,", "\"bastion_foundry\":\"1\",",
        "\"bastion_foundry\":01,", "\"bastion_foundry\":true,"
    }){
        auto src=std::string(old_row); src.insert(src.find('\n')+1,entry);
        {std::ofstream o("state.json");o<<src;}
        World_Settings st;st.bastion_foundry=true;
        assert(file.load(st)&&!st.bastion_foundry);
        assert(file.save(st)&&bytes(file.get_path())==old_row);
    }
    auto fresh=std::string(old_row);fresh.insert(fresh.find('\n')+1,"\"bastion_foundry\":1,");
    {std::ofstream o("state.json");o<<fresh;}
    World_Settings st;
    assert(file.load(st)&&st.bastion_foundry);
    assert(file.save(st)&&file.load(st)&&st.bastion_foundry);
    assert(bytes(file.get_path()).find("\"bastion_foundry\": 1")!=std::string::npos);
    for(const std::string name:{"overworld","nether","end"}){
        std::string error;
        const auto created=World_Catalog::create_world("Foundry "+name,"31337",true,"Classic",name,"Plains",error);
        assert(created&&error.empty());
        World_Settings state;
        assert(World_File(World_Catalog::world_path(*created)/"world.json").load(state));
        assert(state.generation_algorithm==9&&state.bastion_foundry==(name=="overworld"||name=="nether"));
    }
    std::cout<<"PASS exact World_File legacy bytes, strict Bastion foundry opt-in, fresh Overworld/Nether creation and End exclusion\n";
}
