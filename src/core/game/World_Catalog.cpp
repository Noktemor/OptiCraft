#include "world/storage/Hardcore_Death.h"
#include "core/game/World_Catalog.h"

#include "world/storage/World_File.h"
#include "world/storage/World_Checkpoint.h"
#include "world/dimensions/Dimension.h"
#include "utils/text/Localization.h"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <random>

namespace World_Catalog {
namespace fs = std::filesystem;
namespace {
constexpr const char* k_worlds_root = "worlds";

    std::string sanitize_dir_name(const std::string& name) {
        std::string out;
        for (const char c : name) {
            const unsigned char u = static_cast<unsigned char>(c);
            if (std::isalnum(u) || c == '_' || c == '-') out += static_cast<char>(std::tolower(u));
            else if (c == ' ' && !out.empty() && out.back() != '_') out += '_';
        }
        while (!out.empty() && out.back() == '_') out.pop_back();
        return out.empty() ? "world" : out;
    }

    std::string unique_dir_name(const std::string& base) {
        std::error_code ec;
        std::string candidate = base;
        for (int i = 2; fs::exists(fs::path(k_worlds_root) / candidate, ec); ++i) {
            candidate = base + "_" + std::to_string(i);
        }
        return candidate;
    }

    std::uint32_t seed_from_text(const std::string& text) {
        if (text.empty()) {
            std::random_device rd;
            return rd() & 0x7fffffffu;
        }
        bool numeric = text.size() <= 9;
        for (const char c : text) if (!std::isdigit(static_cast<unsigned char>(c))) numeric = false;
        if (numeric) return static_cast<std::uint32_t>(std::stoul(text));
        std::uint32_t h = 0; // как String.hashCode в Java: одинаковый текст — одинаковый мир
        for (const char c : text) h = h * 31u + static_cast<unsigned char>(c);
        return h & 0x7fffffffu;
    }

    std::string trim(const std::string& s) {
        size_t a = 0, b = s.size();
        while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
        while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
        return s.substr(a, b - a);
    }
}

std::filesystem::path world_path(const std::string& directory) {
    return fs::path(k_worlds_root) / directory;
}

    std::string now_string() {
        const std::time_t t = std::time(nullptr);
        std::tm tm_buf{};
#ifdef _WIN32
        localtime_s(&tm_buf, &t);
#else
        localtime_r(&t, &tm_buf);
#endif
        char buffer[32];
        std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M", &tm_buf);
        return buffer;
    }
std::vector<World_Info> list_worlds() {
    struct Item { World_Info info; std::string played; };
    std::vector<Item> items;
    std::error_code ec;
    if (!fs::exists(k_worlds_root, ec)) return {};
    for (const auto& entry : fs::directory_iterator(k_worlds_root, ec)) {
        if (!entry.is_directory()) continue;
        const std::string dir = entry.path().filename().string();
        const auto metadata = World_Checkpoint::metadata(entry.path());
        if (metadata.empty()) continue;
        World_File file(metadata);
        World_Settings st;
        if (!file.load(st) || !(st.generation_algorithm>=6u && st.generation_algorithm<=generation_algorithm)) continue;
        Item item;
        item.info.dir = dir;
        item.info.name = st.name;
        item.info.detail = st.name + " (" + dir + (st.last_played.empty() ? "" : ", " + st.last_played) + ")";
        if(Hardcore_Rules::enabled(st.hardcore)){
            const auto marker=Hardcore_Death::read(entry.path(),st.seed);
            if(marker==Hardcore_Death::Marker::Invalid)continue;
            if(marker==Hardcore_Death::Marker::Confirmed&&!Hardcore_Rules::dead(st.hardcore))st.hardcore=Hardcore_Rules::State::Dead;
        }
        const auto mode=Hardcore_Rules::enabled(st.hardcore)?Hardcore_Rules::locale_key(st.hardcore,st.hardcore_tier):
            st.game_mode=="survival"?"mode.survival":st.game_mode=="spectator"?"mode.spectator":"mode.creative";
        item.info.detail2 = tr("worlds.detail", {tr(mode),
                                                 st.generation_folder, std::to_string(st.seed)});
        item.played = st.last_played;
        items.push_back(std::move(item));
    }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        if (a.played != b.played) return a.played > b.played;   // свежие сверху
        return a.info.dir < b.info.dir;
    });
    std::vector<World_Info> out;
    out.reserve(items.size());
    for (Item& item : items) out.push_back(std::move(item.info));
    return out;
}

std::optional<std::string> create_world(const std::string& name, const std::string& seed_text, bool survival,
                        const std::string& generation_folder, const std::string& dimension,
                        const std::string& biome, std::string& error,bool hardcore,Hardcore_Rules::Tier hardcore_tier) {
    if(!Hardcore_Rules::valid_tier(unsigned(hardcore_tier))||(!hardcore&&hardcore_tier!=Hardcore_Rules::Tier::Classic)){error="Invalid hardcore profile";return std::nullopt;}
    std::string clean = trim(name);
    if (clean.empty()) clean = tr("create.world_name_default");

    World_Settings st;
    st.name = clean;
    st.generation_folder = generation_folder;
    const auto* dim = find_dimension_info(dimension);
    if (!dim) { error = "Unknown dimension: " + dimension; return std::nullopt; }
    st.dimension = dimension;
    st.biome = biome;
    st.seed = seed_from_text(trim(seed_text));
    st.generation_algorithm = generation_algorithm;
    st.hydrology_revision = 2; // new worlds only; saved revision is immutable
    st.classic_landmarks = true;
    st.heathwatch_landmarks = true;
    st.rift_equipment_rewards = true;
    st.rift_shrines = true;
    st.rift_well_rooms = true;
    st.cold_families_v1 = true;
    st.web_riders_v1 = st.generation_algorithm==9u && dim->id==Dimension_Id::Overworld &&
        dim->ground && dim->terrain==Terrain_Mode::Noise;
    st.ocean_salvage_halls=st.web_riders_v1; // same fresh V9 Noise Overworld gate
    st.bastion_foundry=st.generation_algorithm==9u&&st.classic_landmarks&&
        (st.web_riders_v1||dim->id==Dimension_Id::Nether);
    st.rift_pass_routes=st.generation_algorithm==9u&&st.classic_landmarks&&
        (st.web_riders_v1||dim->id==Dimension_Id::End||dim->id==Dimension_Id::Nether);
    st.village_night_watch=st.web_riders_v1&&dim->villages;
    st.marsh_hut_residents=st.web_riders_v1&&st.classic_landmarks;
    st.bird_raids_v1=st.web_riders_v1;
    st.storm_raid_v1=st.web_riders_v1;
    st.jungle_shrine_puzzles = true;
    st.snow_refuges = true;
    st.desert_cisterns = true;
    st.mine_broods = st.generation_algorithm == 9u && st.classic_landmarks &&
        dim->id == Dimension_Id::Overworld && dim->ground && dim->terrain == Terrain_Mode::Noise;
    st.stone_borer_nests = true;
    st.game_mode = (survival||hardcore) ? "survival" : "creative";
    if(hardcore){st.hardcore=Hardcore_Rules::State::Alive;st.hardcore_tier=hardcore_tier;st.difficulty=Hardcore_Rules::base_difficulty(hardcore_tier);
        st.game_rules.set(World_Game_Rules::Rule::Keep_Inventory,false);}
    st.last_played = now_string();

    const std::string dir = unique_dir_name(sanitize_dir_name(clean));
    World_File file(fs::path(k_worlds_root) / dir / "world.json");
    if (!file.save(st)) {
        error = "Cannot write world files";
        return std::nullopt;
    }
    return dir;
}

}
