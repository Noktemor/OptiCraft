#ifndef OPTICRAFT_WORLD_CATALOG_H
#define OPTICRAFT_WORLD_CATALOG_H

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include "core/game/Hardcore_Rules.h"

namespace World_Catalog {
struct World_Info {
    std::string dir;      // имя папки в worlds/
    std::string name;
    std::string detail;   // "name (папка, дата)"
    std::string detail2;  // "Survival, Classic, seed N"
};
inline constexpr std::uint32_t generation_algorithm = 9;
std::filesystem::path world_path(const std::string& directory);
std::string now_string();
std::vector<World_Info> list_worlds();
std::optional<std::string> create_world(const std::string& name, const std::string& seed_text,
    bool survival, const std::string& generation_folder, const std::string& dimension,
    const std::string& biome, std::string& error,bool hardcore=false,Hardcore_Rules::Tier hardcore_tier=Hardcore_Rules::Tier::Classic);
}

#endif
