#include "world/storage/World_File.h"
#include "entities/effects/Player_Burn.h"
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
    fs::path path=fs::temp_directory_path()/("opticraft-bed-settings-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Scratch(){assert(fs::create_directories(path));fs::current_path(path);}
    ~Scratch(){std::error_code error;fs::current_path(start,error);fs::remove_all(path,error);}
};

int main(){
    Scratch tmp;
    const World_File file{"world.json"};
    World_Settings baseline;
    baseline.seed=140;baseline.generation_algorithm=9;baseline.name="old world";
    baseline.player_effects="1 0 0 0 0";baseline.player_absorption=245;
    baseline.player_burn_v1=165;baseline.storm_raid_v1=true;
    assert(file.save(baseline));
    const auto legacy=bytes(file.get_path());
    const Bed_Respawn::Anchor anchor{-31,68,32,3};
    const auto run=[&](const std::string& extra,std::optional<Bed_Respawn::Anchor> expected){
        std::string row=legacy;row.insert(row.find('\n')+1,extra);
        {std::ofstream out(file.get_path());assert(out);out<<row;}
        auto read=baseline;read.bed_respawn=anchor; // missing field must clear stale destination
        assert(file.load(read)&&read.bed_respawn==expected&&read.player_burn_v1==165);
        assert(read.player_absorption==245&&read.player_effects=="1 0 0 0 0");
        assert(read.storm_raid_v1&&read.seed==140&&read.generation_algorithm==9);
        assert(file.save(read));
        if(!expected)assert(bytes(file.get_path())==legacy);
    };
    run("",{});
    for(const auto* bad:{
        "\"other\":{\"bed_respawn_v1\":\"R1 -31 68 32 3\"},",
        "\"bed_respawn_v1\":null,","\"bed_respawn_v1\":12,",
        "\"bed_respawn_v1\":\"R1 31 1025 32 3\",","\"bed_respawn_v1\":\"R1 -31 68 32 16\",",
        "\"bed_respawn_v1\":\"R1 -31 68 32 3\",\"bed_respawn_v1\":\"R1 -31 68 32 3\",",
        "\"bed_respawn_v1\":\"R1 -31 68 32 \\u0033\","
    })run(bad,{});
    run("\"bed_respawn_v1\":\"R1 -31 68 32 3\",",anchor);
    World_Settings reopened;
    assert(file.load(reopened)&&reopened.bed_respawn==anchor);
    reopened.dimension="nether";
    assert(file.save(reopened)&&file.load(reopened)&&reopened.bed_respawn==anchor);
    const World_File other{"unrelated.json"};
    assert(other.save(baseline)&&other.load(reopened)&&!reopened.bed_respawn);
    // Watershed revision is part of the world's authoritative terrain
    // identity; missing old fields continue to reproduce old settings bytes.
    assert(other.save(baseline)&&bytes(other.get_path()).find("hydrology_revision")==std::string::npos);
    reopened.hydrology_revision=2;assert(other.load(reopened)&&reopened.hydrology_revision==1);
    auto compact=baseline;compact.hydrology_revision=2;
    assert(other.save(compact)&&other.load(reopened)&&reopened.hydrology_revision==2);
    assert(bytes(other.get_path()).find("\"hydrology_revision\": 2")!=std::string::npos);
    compact.generation_algorithm=8;assert(!other.save(compact));
    for(const char* field:{"\"hydrology_revision\":3,","\"hydrology_revision\":null,","\"hydrology_revision\":2,\"hydrology_revision\":1,"}){
        auto invalid=legacy;invalid.insert(invalid.find('\n')+1,field);
        {std::ofstream out(other.get_path());out<<invalid;}
        assert(!other.load(reopened));
    }
    std::cout<<"PASS old World_File bytes and prior states, valid bed anchor reopen across dimension/world isolation, refusal of invalid fields\n";
}
