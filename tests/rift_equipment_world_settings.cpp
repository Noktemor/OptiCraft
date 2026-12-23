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
    fs::path path=fs::temp_directory_path()/("opticraft-rift-settings-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Scratch(){const bool made=fs::create_directories(path);assert(made);fs::current_path(path);}
    ~Scratch(){std::error_code error;fs::current_path(start,error);fs::remove_all(path,error);}
};

int main(){
    Scratch scratch;
    static constexpr std::string_view old_row=R"JSON({
  "name": "Rift Legacy",
  "generation_folder": "Classic",
  "seed": 96,
  "generation_algorithm": 8,
  "dimension": "end",
  "biome": "Plains",
  "game_mode": "survival",
  "last_played": "2000-01-01 12:00",
  "classic_landmarks": 1,
  "stone_borer_nests": 1,
  "heathwatch_landmarks": 1,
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
    World_Settings load;load.rift_equipment_rewards=true;
    assert(legacy.load(load)&&!load.rift_equipment_rewards&&load.generation_algorithm==8&&load.stone_borer_nests);
    assert(load.dimension=="end"&&load.heathwatch_landmarks&&load.seed==96&&load.player_y==72.5f);
    assert(legacy.save(load)&&bytes(legacy.get_path())==old_row);

    auto explicit_flag=std::string(old_row);
    const auto place=explicit_flag.find("  \"player_x\"");
    assert(place!=std::string::npos);
    explicit_flag.insert(place,"  \"rift_equipment_rewards\": 0,\n");
    {std::ofstream out(legacy.get_path());out<<explicit_flag;}
    load.rift_equipment_rewards=true;
    assert(legacy.load(load)&&!load.rift_equipment_rewards&&load.generation_algorithm==8);
    assert(legacy.save(load)&&bytes(legacy.get_path())==old_row);

    std::string err;
    const auto fresh=World_Catalog::create_world("Rift Test", "96", true, "Classic", "overworld", "Plains",err);
    assert(fresh&&err.empty());
    const World_File file(World_Catalog::world_path(*fresh)/"world.json");
    World_Settings next;
    assert(file.load(next)&&next.rift_equipment_rewards&&next.generation_algorithm==9&&next.seed==96);
    for(const char* dimension:{"end","nether","overworld"}){
        next.dimension=dimension;assert(file.save(next));
        assert(bytes(file.get_path()).find("\"rift_equipment_rewards\": 1")!=std::string::npos);
        World_Settings reopened;
        assert(file.load(reopened)&&reopened.rift_equipment_rewards&&reopened.dimension==dimension&&
               reopened.generation_algorithm==9&&reopened.seed==96);
        next=reopened;
    }
    std::cout<<"PASS: old V8 byte-identical raw World_File save, defaults/explicit false reset, actual new-world catalog emits flag, unchanged V9 seed and persisted flag through End, Nether, Overworld metadata\n";
}
